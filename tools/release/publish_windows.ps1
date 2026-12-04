# Mote · Windows 在线更新发布（OSS 清单 + 绿色包 zip，更新清单 Schema v2）
#
# 输入：tools/package/package_windows.ps1 产出的 dist\Mote-Windows.zip
# 动作：门禁校验 → 生成 manifest.json（v2）+ 同源 manifest.sig 信封 → 上传 OSS → 线上校验
#
# 与 macOS 的 publish_macos.sh 对齐：
#   macOS   appcast.xml（Sparkle 验签）+ manifest.json（v2）→ .dmg
#   Windows 没有签名/安装器机制，只发 manifest.json（v2）→ 绿色包 zip
# 客户端只读 platforms.windows：artifacts.portable 为默认更新包，
# artifacts.setup 为安装版，避免把 .dmg 当成 Windows 安装包。
#
# 目录约定（v2 命名）：
#   oss://<bucket>/mote/mote-<version>-win64-portable.zip   长缓存 immutable
#   oss://<bucket>/mote/updates/<channel>/manifest.json     60 秒缓存
# 对外地址：
#   https://dl.xiaotu.online/mote/updates/stable/manifest.json   ← 客户端读取
#
# 依赖：python + oss2（python -m pip install oss2），凭据用环境变量或凭据文件
#
# 用法：
#   powershell -ExecutionPolicy Bypass -File tools\release\publish_windows.ps1
#   powershell -ExecutionPolicy Bypass -File tools\release\publish_windows.ps1 -SkipUpload
#   powershell -ExecutionPolicy Bypass -File tools\release\publish_windows.ps1 -ZipPath dist\x.zip
#   powershell -ExecutionPolicy Bypass -File tools\release\publish_windows.ps1 -Build 42
#   powershell -ExecutionPolicy Bypass -File tools\release\publish_windows.ps1 -Rollout 10
#   powershell -ExecutionPolicy Bypass -File tools\release\publish_windows.ps1 -WinUpdate legacy  # 回退旧壳（默认已是 fenestra）
#   默认 -WinUpdate fenestra：与构建缓存 MOTE_FENESTRA_SHELL 一致性由脚本断言（joint-flip，
#   见 docs/设计-joint-flip-windows默认发布链翻转.md）
#   powershell -ExecutionPolicy Bypass -File tools\release\publish_windows.ps1 `
#       -Mandatory -MandatoryReason SECURITY -MandatoryDeadline 2026-12-01T00:00:00Z
#   powershell -ExecutionPolicy Bypass -File tools\release\publish_windows.ps1 `
#       -HotfixReason "崩溃热修，macOS 包顺延"   # 单平台热修：显式声明两平台 build 漂移
#
# -Build 可省略：依次从 build\windows\CMakeCache.txt、zip 内 Mote.exe 的
# "MOTE_BUILD=<digits>" 标记自动识别，识别后与二进制交叉校验。
# 正式发布必须让 build 等于 tag <project>-v<semver>+<build> 里的 build（读本项目根
# BUILD.txt）；tools\package\package_windows.ps1 未传 -Build 时同样读 BUILD.txt。

param(
    [string]$ZipPath = "",
    [string]$SetupPath = "",
    [ValidateSet("stable", "beta")][string]$Channel = "stable",
    [string]$CdnDomain = "https://dl.xiaotu.online",
    [string]$ProductDir = "mote",
    [string]$MinOs = "10.0",
    [string]$Build = "",
    [string]$EnvFile = "",
    [int]$Rollout = 100,
    [switch]$Mandatory,
    [string]$MandatoryReason = "",
    [string]$MandatoryDeadline = "",
    [ValidateSet("legacy", "fenestra")][string]$WinUpdate = "fenestra",
    [string]$HotfixReason = "",
    [switch]$SkipUpload
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

function Fail([string]$message) {
    Write-Host "[失败] $message"
    exit 1
}

# 单平台热修的显式声明：给了参数就必须给实质原因（早拒，别等清单生成完才报错）。
if ($HotfixReason -and -not $HotfixReason.Trim()) {
    Fail "-HotfixReason 不能只含空白：要么给实质原因，要么别传"
}

# 壳形态一致性断言（joint-flip）：-WinUpdate 必须与构建缓存的 MOTE_FENESTRA_SHELL 一致。
# guard 的 loader 同层门禁分不出壳形态（旧壳 zip 也带 WebView2Loader.dll），
# 「构建 fenestra / 发布 legacy」这类错配必须在这里变红而不是静默发错形态。
# 缓存缺失时不阻断（产物可能来自其他目录），由 guard --win-update fenestra 兜底。
$shellCachePath = Join-Path $root "build\windows\CMakeCache.txt"
if (Test-Path -LiteralPath $shellCachePath) {
    $cacheFenestra = [bool]((Get-Content -LiteralPath $shellCachePath -Raw) -match 'MOTE_FENESTRA_SHELL:BOOL=ON')
    if ($cacheFenestra -ne ($WinUpdate -eq "fenestra")) {
        $cacheForm = if ($cacheFenestra) { "fenestra" } else { "legacy" }
        Fail "-WinUpdate $WinUpdate 与构建缓存壳形态（MOTE_FENESTRA_SHELL → $cacheForm）不一致：请用匹配的 -WinUpdate，或重新构建目标壳"
    }
}

# 灰度 / 强制更新参数校验：唯一实现在 tools/release/publish_args.py（三仓库共享）。
# 非 0 退出直接 exit 2，脚本里不再重复 if 校验。
# Windows 上 python3 常是 Microsoft Store 的占位程序（退出码 9009），优先用 python
$pyArgs = Get-Command python -ErrorAction SilentlyContinue
if (-not $pyArgs) { $pyArgs = Get-Command python3 -ErrorAction SilentlyContinue }
if (-not $pyArgs) { Fail "找不到 python（publish_args / manifest_v2 需要）" }
$mandatoryArg = if ($Mandatory) { "1" } else { "0" }
$argsOutput = & $pyArgs.Source (Join-Path $root "tools\release\publish_args.py") validate `
    "--product=mote" "--rollout=$Rollout" "--mandatory=$mandatoryArg" `
    "--mandatory-reason=$MandatoryReason" "--mandatory-deadline=$MandatoryDeadline" --emit sh
if ($LASTEXITCODE -ne 0) {
    $argsOutput | Out-Host
    Write-Host "[失败] 发布参数校验失败（publish_args.py 退出码 $LASTEXITCODE）"
    exit 2
}
foreach ($line in @($argsOutput)) {
    if ($line -notmatch "^([A-Z_]+)='(.*)'$") { continue }
    $key = $Matches[1]
    $val = $Matches[2].Replace("'\''", "'")
    switch ($key) {
        "ROLLOUT_PERCENT"    { $Rollout = [int]$val }
        "MANDATORY_ON"       { $Mandatory = ($val -eq "1") }
        "MANDATORY_REASON"   { $MandatoryReason = $val }
        "MANDATORY_DEADLINE" { $MandatoryDeadline = $val }
    }
}

# 凭据：环境变量优先，其次读 %USERPROFILE%\.config\xiaotu-updates\.env（与 macOS 同路径风格）
function Import-EnvFile([string]$path) {
    if (-not (Test-Path $path)) { return }
    Get-Content $path | ForEach-Object {
        $line = $_.Trim()
        if (-not $line -or $line.StartsWith("#")) { return }
        $pair = $line -split "=", 2
        if ($pair.Count -ne 2) { return }
        $name = $pair[0].Trim()
        if ($name -match '^export\s+(.+)$') { $name = $Matches[1].Trim() }
        $value = $pair[1].Trim().Trim('"').Trim("'")
        if ($name) { Set-Item -Path "Env:$name" -Value $value }
    }
}

if (-not $EnvFile) { $EnvFile = Join-Path $env:USERPROFILE ".config\xiaotu-updates\.env" }
Import-EnvFile $EnvFile

Write-Host "===== Mote 发布 · Windows ====="

Write-Host "[1/6] 读取版本与产物"
$versionLine = Get-Content -LiteralPath (Join-Path $root "VERSION.txt") | Select-Object -First 1
if (-not $versionLine) { Fail "无法从 VERSION.txt 读取版本号" }
$Version = $versionLine.Trim()

# v2 清单 windows 平台必须带 build（客户端同版本比对构建号）。
# 构建号解析顺序：-Build 显式传入 → CMakeCache → zip 内 Mote.exe 的
# "MOTE_BUILD=<digits>" 标记。三者取到后仍会交叉校验，避免清单写的 build 与
# 二进制不一致（那会让客户端反复提示同一版本、装完还是旧包）。
$BuildSource = "参数 -Build"
if ([string]::IsNullOrWhiteSpace($Build)) {
    $cachePath = Join-Path $root "build\windows\CMakeCache.txt"
    if (Test-Path -LiteralPath $cachePath) {
        $cacheText = Get-Content -LiteralPath $cachePath -Raw
        $match = [regex]::Match($cacheText, 'MOTE_BUILD:[A-Z]+=(\d+)')
        if ($match.Success) { $Build = $match.Groups[1].Value; $BuildSource = "CMakeCache" }
    }
}
if ([string]::IsNullOrWhiteSpace($Build)) {
    # 兜底：直接从产物里的 MOTE_BUILD 标记识别（package_windows.ps1 自动注入）
    if ([string]::IsNullOrWhiteSpace($ZipPath)) { $ZipPath = Join-Path $root "dist\Mote-Windows.zip" }
    if (Test-Path -LiteralPath $ZipPath) {
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $zipForBuild = [IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $ZipPath).Path)
        try {
            $entryForBuild = $zipForBuild.Entries | Where-Object {
                $_.FullName.EndsWith("Mote.exe", [StringComparison]::OrdinalIgnoreCase)
            } | Select-Object -First 1
            if ($entryForBuild) {
                $tmpExe = Join-Path $env:TEMP ("mote-build-" + [guid]::NewGuid().ToString("N") + ".exe")
                [IO.Compression.ZipFileExtensions]::ExtractToFile($entryForBuild, $tmpExe)
                try {
                    $ascii = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($tmpExe))
                    $m = [regex]::Match($ascii, 'MOTE_BUILD=(\d+)')
                    if ($m.Success) { $Build = $m.Groups[1].Value; $BuildSource = "zip 内 Mote.exe" }
                } finally {
                    Remove-Item $tmpExe -Force -ErrorAction SilentlyContinue
                }
            }
        } finally {
            $zipForBuild.Dispose()
        }
    }
    if ([string]::IsNullOrWhiteSpace($Build)) {
        Fail "无法自动确定构建号：CMakeCache 与 zip 内 Mote.exe 都没有 MOTE_BUILD 标记。请先跑 tools\package\package_windows.ps1（会自动生成构建号并编译），或用 -Build 显式传入"
    }
}
if ($Build -notmatch '^\d+$') { Fail "非法构建号：$Build（应为纯数字）" }

# 二次验证：和 CMakeCache 里的 MOTE_BUILD 一致（防止 shell 手动传 -Build 与编译值不同步）
$cachePath = Join-Path $root "build\windows\CMakeCache.txt"
if (Test-Path -LiteralPath $cachePath) {
    $cacheText = Get-Content -LiteralPath $cachePath -Raw
    $cachedMatch = [regex]::Match($cacheText, 'MOTE_BUILD:[A-Z]+=(\d+)')
    if ($cachedMatch.Success) {
        $cachedBuild = $cachedMatch.Groups[1].Value
        if ($cachedBuild -ne $Build) {
            Fail "-Build $Build 与编译时 CMakeCache MOTE_BUILD=$cachedBuild 不一致；请保持同步（或清理 build 目录重编）"
        }
        Write-Host "构建号：$Build（来源 $BuildSource，CMakeCache 一致 ✓）"
    } else {
        Write-Host "构建号：$Build（来源 $BuildSource，CMakeCache 未找到 MOTE_BUILD，跳过二次验证）"
    }
} else {
    Write-Host "构建号：$Build（来源 $BuildSource，无 CMakeCache，跳过二次验证）"
}

# 签名种子：环境变量优先（CI），其次本地种子文件
$signKeyPath = $null
if (-not [string]::IsNullOrWhiteSpace($env:MOTE_UPDATE_SIGNING_KEY)) {
    $signKeyPath = Join-Path $env:TEMP ("mote-manifest-key-" + [guid]::NewGuid().ToString("N") + ".b64")
    [IO.File]::WriteAllText($signKeyPath, $env:MOTE_UPDATE_SIGNING_KEY.Trim())
} else {
    $signKeyPath = Join-Path $env:USERPROFILE ".config\mote-updates\ed25519_seed.b64"
}
if (-not (Test-Path -LiteralPath $signKeyPath)) {
    Fail "v2 清单签名种子不存在：$signKeyPath（或设置环境变量 MOTE_UPDATE_SIGNING_KEY）"
}

if (-not $ZipPath) { $ZipPath = Join-Path $root "dist\Mote-Windows.zip" }
if (-not (Test-Path $ZipPath)) {
    Fail "zip 不存在：$ZipPath（先跑 tools\package\package_windows.ps1）"
}
$ZipFull = (Resolve-Path $ZipPath).Path

# 安装包可选：存在就一起发（dist\Mote-Setup-<version>.exe，由 build_installer.ps1 生成）
if (-not $SetupPath) { $SetupPath = Join-Path $root "dist\Mote-Setup-$Version.exe" }
$SetupFull = ""
if (Test-Path $SetupPath) {
    $SetupFull = (Resolve-Path $SetupPath).Path
    # Inno 写出的 FileVersion 会补空格（"0.3.7               "），先 Trim 再比
    $setupVersion = (Get-Item $SetupFull).VersionInfo.FileVersion.Trim()
    if ($setupVersion -ne $Version) {
        Fail "安装包版本 $setupVersion 与 VERSION $Version 不一致，先重新打包"
    }
}

Write-Host "[2/6] 门禁：zip 内容与版本必须自洽"
Add-Type -AssemblyName System.IO.Compression.FileSystem
$archive = [IO.Compression.ZipFile]::OpenRead($ZipFull)
try {
    # Compress-Archive 写的是反斜杠分隔，统一成正斜杠再比对
    $names = $archive.Entries | ForEach-Object { $_.FullName -replace '\\', '/' }
    foreach ($required in @("Mote.exe", "WebView2Loader.dll", "web/editor.html",
                            "fonts/JetBrainsMono-Light.ttf")) {
        $hit = $names | Where-Object { $_.EndsWith($required, [StringComparison]::OrdinalIgnoreCase) }
        if (-not $hit) { Fail "zip 缺少 $required" }
    }
    $qt = $names | Where-Object { $_ -match "(^|/)Qt6.*\.dll$" -or $_ -match "(^|/)platforms/qwindows\.dll$" }
    if ($qt) { Fail ("zip 里出现 Qt 产物：" + ($qt -join ", ")) }

    # 从 zip 里取 Mote.exe 的版本号：以产物为准，避免目录里留着旧 exe 时误判
    $entry = $archive.Entries | Where-Object {
        $_.FullName.EndsWith("Mote.exe", [StringComparison]::OrdinalIgnoreCase)
    } | Select-Object -First 1
    $tempExe = Join-Path $env:TEMP ("mote-publish-" + [guid]::NewGuid().ToString("N") + ".exe")
    [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $tempExe)
    try {
        $exeVersion = (Get-Item $tempExe).VersionInfo.FileVersion
    } finally {
        Remove-Item $tempExe -Force -ErrorAction SilentlyContinue
    }
} finally {
    $archive.Dispose()
}

Write-Host "  VERSION           : $Version"
Write-Host "  zip 内 exe 版本   : $exeVersion"
if ($exeVersion -ne $Version) {
    Fail "zip 内 exe 版本 $exeVersion 与 VERSION $Version 不一致，先重新构建打包"
}

$Size = (Get-Item $ZipFull).Length
$Sha256 = (Get-FileHash $ZipFull -Algorithm SHA256).Hash.ToLower()
$PublishedAt = (Get-Date).ToUniversalTime().ToString("yyyy-MM-ddTHH:mm:ssZ")

$SetupSize = 0
$SetupSha256 = ""
$SetupUrl = ""
if ($SetupFull) {
    $SetupSize = (Get-Item $SetupFull).Length
    $SetupSha256 = (Get-FileHash $SetupFull -Algorithm SHA256).Hash.ToLower()
}

# 远端文件名固定按 v2 命名：<product>-<version>-<os>-<arch>-<type>.<ext>
# （本地产物名不变，index.html 与客户端清单都以远端 v2 名为准）
$RemoteName = "mote-$Version-win64-portable.zip"
$V2SetupName = "mote-$Version-win64-setup.exe"
$DownloadUrl = "$CdnDomain/$ProductDir/$RemoteName"
$SetupUrl = "$CdnDomain/$ProductDir/$V2SetupName"
$ManifestKey = "$ProductDir/updates/$Channel/manifest.json"
$ManifestUrl = "$CdnDomain/$ManifestKey"
$EnvelopeKey = "$ProductDir/updates/$Channel/manifest.sig"
$EnvelopeUrl = "$CdnDomain/$EnvelopeKey"

Write-Host ""
Write-Host "  zip          : $ZipFull"
Write-Host "  大小         : $Size 字节"
Write-Host "  SHA256       : $Sha256"
Write-Host "  下载地址     : $DownloadUrl"
Write-Host "  manifest.json: $ManifestUrl"
if ($SetupFull) {
    Write-Host "  setup        : $SetupUrl（$SetupSize 字节）"
    Write-Host "  setup SHA256 : $SetupSha256"
} else {
    Write-Host "  setup        : 未找到 $SetupPath，跳过安装包"
}

Write-Host ""
Write-Host "[3/6] 生成 manifest.json（v2，Ed25519 签名）"
$python = (Get-Command python -ErrorAction SilentlyContinue).Source
if (-not $python) { Fail "找不到 python（manifest_v2 / guard 需要）" }
$manifestPath = Join-Path $root "dist\manifest.json"
$envelopePath = Join-Path $root "dist\manifest.sig"
# platforms.windows.artifacts：portable 为默认更新包，setup 为安装版；
# notes_url 只在本地存在 docs\release-notes-<版本>.html 时才写，并随本次发布一起上传；
# 缺页时不写该字段，客户端就不会出现「查看完整更新说明…」的死链。
$NotesFile = Join-Path $root "docs\release-notes-$Version.html"
$NotesUrl = ""
$NotesKey = ""
if (Test-Path -LiteralPath $NotesFile) {
    $NotesKey = "$ProductDir/release-notes-$Version.html"
    $NotesUrl = "$CdnDomain/$NotesKey"
} else {
    Write-Host "  提示：未找到 docs\release-notes-$Version.html，清单不写 notes_url"
}
$manifestV2Args = @(
    "generate", "--product", $ProductDir, "--channel", $Channel,
    "--platform", "windows", "--version", $Version, "--build", $Build,
    "--min-os", $MinOs, "--key-id", "2026-11",
    "--artifact", "portable=$ZipFull",
    "--rollout", "$Rollout",
    "--key", $signKeyPath, "--out", $manifestPath
)
if ($Mandatory) {
    $manifestV2Args += @("--mandatory", "--mandatory-reason", $MandatoryReason)
    if ($MandatoryDeadline) { $manifestV2Args += @("--mandatory-deadline", $MandatoryDeadline) }
    Write-Host "  更新策略：灰度 $Rollout% · 强制更新（$MandatoryReason$(if ($MandatoryDeadline) { "，截止 $MandatoryDeadline" })）"
} else {
    Write-Host "  更新策略：灰度 $Rollout% · 非强制"
}
if ($SetupFull) { $manifestV2Args += @("--artifact", "setup=$SetupFull") }
if ($NotesUrl) { $manifestV2Args += @("--notes-url", $NotesUrl) }
# 另一平台段可能已在线上：先取线上清单，--prev 合并后整体重签，避免覆盖另一平台段
if (-not (Test-Path -LiteralPath $manifestPath)) {
    try { Invoke-WebRequest -Uri $ManifestUrl -OutFile $manifestPath -UseBasicParsing } catch {
        Remove-Item -LiteralPath $manifestPath -ErrorAction SilentlyContinue
    }
}
if (Test-Path -LiteralPath $manifestPath) { $manifestV2Args += @("--prev", $manifestPath) }
& $python (Join-Path $root "tools\release\manifest_v2.py") @manifestV2Args
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
if (-not (Test-Path -LiteralPath $manifestPath)) { Fail "没有找到清单：$manifestPath" }
$pubHexLine = & $python (Join-Path $root "tools\release\manifest_v2.py") pubkey --key $signKeyPath
$PubHex = ($pubHexLine -join "") -replace '.*：', ''
& $python (Join-Path $root "tools\release\manifest_envelope.py") generate `
    --manifest $manifestPath --out $envelopePath --key $signKeyPath
if ($LASTEXITCODE -ne 0) { Fail "manifest.sig 生成/自验失败" }

Write-Host ""
Write-Host "[3.5/6] 发布门禁（guard，v2）"
$guardArgs = @(
    "--product", $ProductDir, "--kind", "win", "--channel", $Channel,
    # 注：guard.py 已移除 --schema 参数（强制 v2），不再需要传
    "--manifest", $manifestPath, "--pub-hex", $PubHex, "--build", $Build
)
if ($SetupFull) {
    $guardArgs += @("--file", $SetupFull, "--name", $V2SetupName,
                    "--zip", $ZipFull, "--zip-name", $RemoteName)
} else {
    $guardArgs += @("--file", $ZipFull, "--name", $RemoteName)
}
# 始终显式传壳形态（joint-flip 后默认已是 fenestra，不依赖 guard 侧默认值）
$guardArgs += @("--win-update", $WinUpdate)
if ($SkipUpload) { $guardArgs += "--offline" }
# 漂移放行只在这一处注入：preflight 与 verify-live 共用 $guardArgs，
# 漏一处就会出现「产物已上传、verify-live 才炸」的半发布。
if ($HotfixReason) {
    $guardArgs += "--allow-build-drift"
    Write-Host "HOTFIX 显式放行：product=$ProductDir platform=win version=$Version build=$Build reason=$HotfixReason"
}
& $python (Join-Path $root "tools\release\guard.py") preflight @guardArgs
if ($LASTEXITCODE -ne 0) { Fail "guard preflight 未通过（v2 命名/版本/覆盖/内嵌地址/签名）" }

Write-Host ""
if ($SkipUpload) {
    Write-Host "[4/6] [SkipUpload] 跳过上传"
} else {
    Write-Host "[4/6] 上传"
    foreach ($name in @("OSS_ACCESS_KEY_ID", "OSS_ACCESS_KEY_SECRET", "OSS_BUCKET", "OSS_REGION")) {
        if (-not (Get-Item -Path "Env:$name" -ErrorAction SilentlyContinue)) {
            Fail "缺少环境变量 $name（或写进 $EnvFile）"
        }
    }
    $python = (Get-Command python -ErrorAction SilentlyContinue).Source
    if (-not $python) { Fail "找不到 python（上传依赖 oss2）" }

    $uploadScript = Join-Path $env:TEMP "mote-publish-upload.py"
    $pythonCode = @'
import os, oss2
bucket, region = os.environ["OSS_BUCKET"], os.environ["OSS_REGION"]
endpoint = f"https://oss-{region}.aliyuncs.com"
bkt = oss2.Bucket(oss2.Auth(os.environ["OSS_ACCESS_KEY_ID"],
                            os.environ["OSS_ACCESS_KEY_SECRET"]), endpoint, bucket)
bkt.put_object_from_file(os.environ["UPLOAD_ZIP_KEY"], os.environ["UPLOAD_ZIP_PATH"],
                         headers={"Cache-Control": "public, max-age=31536000, immutable",
                                  "Content-Type": "application/zip"})
bkt.put_object_from_file(os.environ["UPLOAD_MANIFEST_KEY"], os.environ["UPLOAD_MANIFEST_PATH"],
                         headers={"Cache-Control": "no-cache, max-age=60",
                                  "Content-Type": "application/json"})
bkt.put_object_from_file(os.environ["UPLOAD_ENVELOPE_KEY"], os.environ["UPLOAD_ENVELOPE_PATH"],
                         headers={"Cache-Control": "no-cache, max-age=60",
                                  "Content-Type": "application/json"})
setup_key = os.environ.get("UPLOAD_SETUP_KEY")
if setup_key:
    bkt.put_object_from_file(setup_key, os.environ["UPLOAD_SETUP_PATH"],
                             headers={"Cache-Control": "public, max-age=31536000, immutable",
                                      "Content-Type": "application/octet-stream"})
notes_key = os.environ.get("UPLOAD_NOTES_KEY")
if notes_key:
    bkt.put_object_from_file(notes_key, os.environ["UPLOAD_NOTES_PATH"],
                             headers={"Cache-Control": "public, max-age=3600",
                                      "Content-Type": "text/html; charset=utf-8"})
print("  zip          -> " + os.environ["UPLOAD_ZIP_KEY"])
print("  manifest.json-> " + os.environ["UPLOAD_MANIFEST_KEY"])
print("  manifest.sig -> " + os.environ["UPLOAD_ENVELOPE_KEY"])
if setup_key:
    print("  setup        -> " + setup_key)
if notes_key:
    print("  release-notes-> " + notes_key)
'@
    [IO.File]::WriteAllText($uploadScript, $pythonCode, (New-Object System.Text.UTF8Encoding($false)))

    $env:UPLOAD_ZIP_PATH = $ZipFull
    $env:UPLOAD_ZIP_KEY = "$ProductDir/$RemoteName"
    $env:UPLOAD_MANIFEST_PATH = $manifestPath
    $env:UPLOAD_MANIFEST_KEY = $ManifestKey
    $env:UPLOAD_ENVELOPE_PATH = $envelopePath
    $env:UPLOAD_ENVELOPE_KEY = $EnvelopeKey
    if ($SetupFull) {
        $env:UPLOAD_SETUP_PATH = $SetupFull
        $env:UPLOAD_SETUP_KEY = "$ProductDir/$V2SetupName"
    } else {
        Remove-Item Env:UPLOAD_SETUP_PATH -ErrorAction SilentlyContinue
        Remove-Item Env:UPLOAD_SETUP_KEY -ErrorAction SilentlyContinue
    }
    if ($NotesKey) {
        $env:UPLOAD_NOTES_PATH = $NotesFile
        $env:UPLOAD_NOTES_KEY = $NotesKey
    } else {
        Remove-Item Env:UPLOAD_NOTES_PATH -ErrorAction SilentlyContinue
        Remove-Item Env:UPLOAD_NOTES_KEY -ErrorAction SilentlyContinue
    }
    & $python $uploadScript
    if ($LASTEXITCODE -ne 0) { Fail "上传失败（python 退出码 $LASTEXITCODE）" }
}

Write-Host ""
Write-Host "[5/6] 线上校验"
if ($SkipUpload) {
    Write-Host "  （跳过）本地清单：$manifestPath"
    Write-Host "  （跳过）本地信封：$envelopePath"
    & $python (Join-Path $root "tools\release\manifest_envelope.py") verify `
        --envelope $envelopePath --manifest $manifestPath --key $signKeyPath
    if ($LASTEXITCODE -ne 0) { Fail "本地 manifest.sig 交叉验证失败" }
} else {
    $ProgressPreference = "SilentlyContinue"
    try {
        $head = Invoke-WebRequest -Uri $DownloadUrl -Method Head -UseBasicParsing -TimeoutSec 30
        if ($head.StatusCode -eq 200 -and [int64]$head.Headers["Content-Length"] -eq $Size) {
            Write-Host "  ✓ zip 可下载，长度与本地一致（$Size 字节）"
        } else {
            Write-Host "  ✗ zip 校验异常：HTTP $($head.StatusCode) 长度 $($head.Headers['Content-Length'])"
        }
    } catch {
        Write-Host "  ✗ zip 不可访问：$($_.Exception.Message)（检查 CDN 缓存或 bucket 权限）"
    }

    try {
        $live = Invoke-WebRequest -Uri $ManifestUrl -UseBasicParsing -TimeoutSec 30
        # PowerShell 5.1 的 ConvertTo-Json 会在冒号后补两个空格，正则不能写死一个空格
        $shaPattern = [regex]::Escape($Sha256)
        $versionPattern = '"version":\s*"' + [regex]::Escape($Version) + '"'
        $setupPattern = '"setup":\s*\{[\s\S]*?"url":\s*"' + [regex]::Escape($SetupUrl) + '"'
        if ($live.StatusCode -eq 200 -and $live.Content -match $shaPattern -and
            $live.Content -match $versionPattern -and
            (-not $SetupFull -or $live.Content -match $setupPattern)) {
            Write-Host "  ✓ manifest.json 版本与 SHA256 均与产物一致"
        } else {
            Write-Host "  ✗ manifest.json 内容异常：$($live.Content)"
        }
    } catch {
        Write-Host "  ✗ manifest.json 不可访问：$($_.Exception.Message)"
    }

    $envelopeLive = Join-Path $env:TEMP "mote-manifest-live.sig"
    $manifestLive = Join-Path $env:TEMP "mote-manifest-live.json"
    try {
        Invoke-WebRequest -Uri $EnvelopeUrl -OutFile $envelopeLive -UseBasicParsing -TimeoutSec 30
        Invoke-WebRequest -Uri $ManifestUrl -OutFile $manifestLive -UseBasicParsing -TimeoutSec 30
    } catch {
        Fail "线上 manifest.sig 或 manifest.json 无法下载，双格式发布校验失败：$($_.Exception.Message)"
    }
    & $python (Join-Path $root "tools\release\manifest_envelope.py") verify `
        --envelope $envelopeLive --manifest $manifestLive --key $signKeyPath
    if ($LASTEXITCODE -ne 0) {
        Fail "线上 manifest.sig 签名或双格式一致性异常；请按回滚 Runbook 立即修复"
    }
    Write-Host "  ✓ 线上 manifest.sig 签名及与 manifest.json 的一致性通过"

    if ($SetupFull) {
        try {
            $head = Invoke-WebRequest -Uri $SetupUrl -Method Head -UseBasicParsing -TimeoutSec 30
            if ($head.StatusCode -eq 200 -and [int64]$head.Headers["Content-Length"] -eq $SetupSize) {
                Write-Host "  ✓ 安装包可下载，长度与本地一致（$SetupSize 字节）"
            } else {
                Write-Host "  ✗ 安装包校验异常：HTTP $($head.StatusCode) 长度 $($head.Headers['Content-Length'])"
            }
        } catch {
            Write-Host "  ✗ 安装包不可访问：$($_.Exception.Message)"
        }
    }
}

Write-Host ""
if (-not $SkipUpload) {
    Write-Host ""
    Write-Host "[5.5/6] 线上门禁（guard）"
    & $python (Join-Path $root "tools\release\guard.py") verify-live @guardArgs
    if ($LASTEXITCODE -ne 0) { Fail "guard verify-live 未通过（清单/大小/SHA/Content-Type）" }
}

Write-Host "[6/6] 本次发布摘要（下载页由 site.js 读取 manifest.json 自动同步，无需手改 index.html）"
Write-Host ("  版本   : v{0}" -f $Version)
Write-Host ("  大小   : {0:N0} 字节（约 {1:N1} MB）" -f $Size, ($Size / 1MB))
Write-Host ("  SHA256 : {0}" -f $Sha256)
Write-Host ("  下载   : {0}" -f $DownloadUrl)
if ($SetupFull) {
    Write-Host ("  setup  : {0:N0} 字节（约 {1:N1} MB）" -f $SetupSize, ($SetupSize / 1MB))
    Write-Host ("  setup SHA256 : {0}" -f $SetupSha256)
    Write-Host ("  setup 下载   : {0}" -f $SetupUrl)
}
Write-Host "================ 完成 ================"
