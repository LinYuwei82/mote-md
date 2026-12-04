# Windows 原生薄外壳打包
# 用法：在已加载 MSVC 环境的 PowerShell 中执行
#   powershell -ExecutionPolicy Bypass -File tools\package\package_windows.ps1
# 产物：dist\Mote-Windows\ 与 dist\Mote-Windows.zip（Windows 发布包）
# zip 尺寸目标按壳形态取：CMakeCache 里 MOTE_FENESTRA_SHELL=ON → 2.5 MB，
# 否则维持旧壳标定的 2 MB；-ZipTargetMB 显式覆盖（见 docs/设计-绿色包尺寸上限按壳形态.md）

param(
    [string]$BuildDir = "",
    [string]$OutName = "Mote-Windows",
    [string]$Build = "",
    # 构建目录里的源 exe 与发布目录里的目标名分开：
    # Fenestra 外壳产物是 MoteFenestraWin.exe，发布时仍落成 Mote.exe，
    # 以复用 Mote.md ProgID / OpenWithProgids 的安装器关联。
    # 未显式传本参数时按 CMakeCache 壳形态自动取 MoteFenestraWin.exe（fenestra 时）。
    [string]$SourceExe = "Mote.exe",
    [string]$OutExeName = "Mote.exe",
    [double]$ZipTargetMB = 0,
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
if (-not $BuildDir) { $BuildDir = Join-Path $root "build/windows" }
$dist = Join-Path $root "dist"
$out = Join-Path $dist $OutName
$zip = Join-Path $dist "$OutName.zip"
$sdk = if ($env:WEBVIEW2_SDK) { $env:WEBVIEW2_SDK } else { "C:/dev/webview2sdk/pkg" }
$loader = Join-Path $sdk "build/native/x64/WebView2Loader.dll"

function Fail([string]$message) {
    Write-Host "[失败] $message"
    exit 1
}

if (-not $SkipBuild) {
    Write-Host "[1/6] 构建原生 Release"
    $versionSource = Join-Path $root "VERSION.txt"
    $buildFile = Join-Path $root "BUILD.txt"
    if (-not (Test-Path -LiteralPath $versionSource)) { Fail "找不到版本来源：$versionSource" }
    $repoVersion = (Get-Content -LiteralPath $versionSource -Raw).Trim()
    Write-Host "项目：mote"
    Write-Host "版本来源：$versionSource = $repoVersion"
    if ([string]::IsNullOrWhiteSpace($Build)) {
        # 计数来源单一化（2026-12-01 起）：只读本项目根 BUILD.txt，不读其他项目/全局位置
        if (-not (Test-Path -LiteralPath $buildFile)) { Fail "找不到构建号来源：$buildFile" }
        $Build = (Get-Content -LiteralPath $buildFile -Raw).Trim()
        if ($Build -notmatch '^\d+$') { Fail "BUILD.txt 必须是纯数字：$Build（$buildFile）" }
        $buildSource = $buildFile
    } else {
        if ($Build -notmatch '^\d+$') { Fail "非法构建号：$Build（应为纯数字）" }
        $buildSource = "-Build 参数"
    }
    Write-Host "构建来源：$buildSource = $Build"
    # -DMOTE_RELEASE_BUILD=ON：发布态门禁（占位构建号 / 缺 Sparkle 等直接 FATAL）
    cmake -S (Join-Path $root "native") --preset windows-release `
        -DMOTE_BUILD="$Build" -DMOTE_RELEASE_BUILD=ON | Out-Host
    if ($LASTEXITCODE -ne 0) { Fail "cmake configure 失败（退出码 $LASTEXITCODE）" }
    cmake --build $BuildDir | Out-Host
    if ($LASTEXITCODE -ne 0) { Fail "cmake --build 失败" }
}

# 壳形态以构建缓存为单一事实来源（与 zip 尺寸上限同一判定）：
# Fenestra 产物名是 MoteFenestraWin.exe，未显式传 -SourceExe 时自动取 Fenestra 产物；
# 显式传参仍以参数为准。判定提前到取 exe 之前，后文尺寸门禁复用该结果。
$cacheFile = Join-Path $BuildDir "CMakeCache.txt"
$fenestraShell = $false
if (Test-Path -LiteralPath $cacheFile) {
    $fenestraShell = [bool]((Get-Content -LiteralPath $cacheFile -Raw) -match 'MOTE_FENESTRA_SHELL:BOOL=ON')
}
if ($fenestraShell -and -not $PSBoundParameters.ContainsKey('SourceExe')) {
    $SourceExe = "MoteFenestraWin.exe"
    Write-Host "[自动] 壳形态 fenestra：-SourceExe MoteFenestraWin.exe"
}

$exe = Join-Path $BuildDir $SourceExe
if (-not (Test-Path $exe)) { Fail "未找到 $exe（先构建或检查 -BuildDir / -SourceExe）" }
if (-not (Test-Path $loader)) { Fail "未找到 $loader（设置 WEBVIEW2_SDK）" }

# 发布清单的 build 必须等于编译时的 MOTE_BUILD，否则客户端会反复提示同一版本；
# 自动构建（上面的 configure）会把构建号写进 CMakeCache，发布脚本直接读取。
if (Test-Path -LiteralPath $cacheFile) {
    $stamp = [regex]::Match((Get-Content -LiteralPath $cacheFile -Raw), 'MOTE_BUILD:[A-Z]+=(\d+)').Groups[1].Value
    if ($stamp -and $stamp -ne "0") {
        Write-Host "构建号 MOTE_BUILD=$stamp（发布时清单必须写同一个值）"
    } else {
        Write-Host "[提示] 本次构建未设置 MOTE_BUILD，发布脚本会从 zip 内 Mote.exe 自动识别构建号"
    }
}

Write-Host "[2/6] 清理并创建产物目录"
if (Test-Path $out) { Remove-Item $out -Recurse -Force }
if (Test-Path $zip) { Remove-Item $zip -Force }
New-Item -ItemType Directory -Force -Path $out | Out-Null

Write-Host "[3/6] 复制可执行文件与 WebView2 Loader"
Copy-Item $exe (Join-Path $out $OutExeName)
Copy-Item $loader $out
# CMake 已把 loader 拷到构建目录；以 SDK 里那份为准再覆盖一次，版本不受构建目录残留影响

Write-Host "[4/6] 复制页面资源、示例与许可证"
# 外壳在 exe 同级的 web/ 与 fonts/ 里找编辑器和内嵌字体，缺一不可
Copy-Item (Join-Path $BuildDir "web") $out -Recurse
Copy-Item (Join-Path $BuildDir "fonts") $out -Recurse
$samples = Join-Path $out "samples"
New-Item -ItemType Directory -Force -Path $samples | Out-Null
Copy-Item (Join-Path $root "resources/samples/welcome.md") $samples
Copy-Item (Join-Path $root "resources/samples/sample-diagram.png") $samples
$licenses = Join-Path $out "licenses"
New-Item -ItemType Directory -Force -Path $licenses | Out-Null
Copy-Item (Join-Path $root "resources/fonts/OFL.txt") (Join-Path $licenses "JetBrainsMono-OFL.txt")
Copy-Item (Join-Path $root "LICENSE") (Join-Path $licenses "LICENSE-AGPL-3.0.txt")

Write-Host "[5/6] 自检：无 Qt 依赖"
$qtFiles = Get-ChildItem $out -Recurse -File | Where-Object { $_.Name -like "Qt6*.dll" }
if ($qtFiles) { Fail ("产物里出现 Qt DLL：" + ($qtFiles.Name -join ", ")) }
if (Test-Path (Join-Path $out "platforms/qwindows.dll")) { Fail "产物里出现 platforms/qwindows.dll" }

$dumpbin = Get-Command dumpbin.exe -ErrorAction SilentlyContinue
if (-not $dumpbin) {
    $vsRoot = "C:\Program Files\Microsoft Visual Studio\2022"
    $candidate = Get-ChildItem $vsRoot -Recurse -Filter dumpbin.exe -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -like "*Hostx64\x64*" } | Select-Object -First 1
    if ($candidate) { $dumpbin = $candidate.FullName }
}
if (-not $dumpbin) { Fail "找不到 dumpbin.exe（在 VS 开发者环境中运行）" }
$dump = & $dumpbin /dependents (Join-Path $out $OutExeName) | Out-String
$deps = [regex]::Matches($dump, "(?im)^\s*([A-Za-z0-9_.\-]+\.dll)\s*$") |
    ForEach-Object { $_.Groups[1].Value }
$allowed = @(
    "USER32.dll", "ole32.dll", "OLEAUT32.dll", "ADVAPI32.dll", "SHLWAPI.dll",
    "SHELL32.dll", "COMCTL32.dll", "KERNEL32.dll", "GDI32.dll", "COMDLG32.dll",
    "VERSION.dll", "WINMM.dll", "WS2_32.dll", "DWMAPI.dll", "UXTHEME.dll",
    "WINHTTP.dll", "BCRYPT.dll", "DBGHELP.dll", "ntdll.dll", "WebView2Loader.dll"
)
$unexpected = $deps | Where-Object { $allowed -notcontains $_ -and $_ -notlike "api-ms-*" }
if ($unexpected) { Fail ("依赖里出现非系统/非 Loader DLL：" + ($unexpected -join ", ")) }

Write-Host "[6/6] 压缩"
Compress-Archive -Path $out -DestinationPath $zip -Force

# 壳形态判定已在取源 exe 处完成（$fenestraShell，缓存缺失时为 false 兜底）：
# fenestra 框架产物更大，zip 目标 2.5 MB；旧壳维持 2 MB。反向误配（legacy 缓存配
# fenestra exe）仍按 2 MB 卡死，倒逼正确用法。
$zipTargetMB = if ($ZipTargetMB -gt 0) { $ZipTargetMB } elseif ($fenestraShell) { 2.5 } else { 2 }
$form = if ($fenestraShell) { "fenestra" } else { "legacy" }

$exeSize = (Get-Item (Join-Path $out $OutExeName)).Length
$loaderSize = (Get-Item (Join-Path $out "WebView2Loader.dll")).Length
$zipSize = (Get-Item $zip).Length
Write-Host ""
Write-Host "原生打包完成："
Write-Host ("  exe     {0:N0} 字节" -f $exeSize)
Write-Host ("  loader  {0:N0} 字节" -f $loaderSize)
Write-Host ("  zip     {0:N0} 字节  {1}" -f $zipSize, $zip)
Write-Host ("  deps    " + ($deps -join ", "))
if (($exeSize + $loaderSize) -gt 3MB) { Fail "exe + loader 超过 3 MB 目标" }
if ($zipSize -gt ($zipTargetMB * 1MB)) {
    Fail ("zip 超过 {0} MB 目标（壳形态 {1}）：{2:N0} 字节" -f $zipTargetMB, $form, $zipSize)
}
