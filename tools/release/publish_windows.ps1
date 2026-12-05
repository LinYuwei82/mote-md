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

# 构建号识别、zip 校验、OSS 上传与下载检查的实现位于同目录函数库。
. (Join-Path $PSScriptRoot "publish_windows_lib.ps1")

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
if (-not $EnvFile) { $EnvFile = Join-Path $env:USERPROFILE ".config\xiaotu-updates\.env" }
Import-EnvFile $EnvFile

Write-Host "===== Mote 发布 · Windows ====="

Write-Host "[1/6] 读取版本与产物"
$versionLine = Get-Content -LiteralPath (Join-Path $root "VERSION.txt") | Select-Object -First 1
if (-not $versionLine) { Fail "无法从 VERSION.txt 读取版本号" }
$Version = $versionLine.Trim()

# v2 清单 windows 平台必须带 build（客户端同版本比对构建号）。
# 顺序：-Build → CMakeCache → zip 内 Mote.exe；取得后再与 CMakeCache 交叉校验。
$BuildSource = "参数 -Build"
if ([string]::IsNullOrWhiteSpace($Build)) {
    $cachePath = Join-Path $root "build\windows\CMakeCache.txt"
    if (Test-Path -LiteralPath $cachePath) {
        $cacheText = Get-Content -LiteralPath $cachePath -Raw
        $match = [regex]::Match($cacheText, 'MOTE_BUILD:[A-Z]+=(\d+)')
        if ($match.Success) { $Build = $match.Groups[1].Value; $BuildSource = "CMakeCache" }
    }
}
$buildInfo = Complete-WindowsBuild -Root $root -Build $Build `
    -BuildSource $BuildSource -ZipPath $ZipPath
$Build = $buildInfo.Build
$BuildSource = $buildInfo.BuildSource
$ZipPath = $buildInfo.ZipPath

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
$exeVersion = Test-WindowsPackage -ZipFull $ZipFull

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

    $uploadParams = @{
        Python = $python
        ZipFull = $ZipFull
        RemoteName = $RemoteName
        ProductDir = $ProductDir
        ManifestPath = $manifestPath
        ManifestKey = $ManifestKey
        EnvelopePath = $envelopePath
        EnvelopeKey = $EnvelopeKey
        SetupFull = $SetupFull
        V2SetupName = $V2SetupName
        NotesFile = $NotesFile
        NotesKey = $NotesKey
    }
    Publish-WindowsArtifacts @uploadParams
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
    $downloadParams = @{
        DownloadUrl = $DownloadUrl
        Size = $Size
        ManifestUrl = $ManifestUrl
        Version = $Version
        Sha256 = $Sha256
        SetupFull = $SetupFull
        SetupUrl = $SetupUrl
        SetupSize = $SetupSize
    }
    Test-WindowsDownloads @downloadParams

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
