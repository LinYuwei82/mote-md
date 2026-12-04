# 01_setup.ps1 - Fenestra Windows acceptance (case A): checkout + WebView2 SDK + test version stamp
$ErrorActionPreference = 'Stop'
$root = 'C:\Users\Lin\dev\mote-fenestra-acceptance'
$mote = Join-Path $root 'mote'
$fen  = Join-Path $mote 'extern\fenestra'
$moteSha = '96dc85fc21c90630158b5151e7c32adce6cf7db3'
$fenRef  = '05962bdf41c9145282e607843c25a76a42ee24d3'

New-Item -ItemType Directory -Force $root | Out-Null

# ninja ships with VS BuildTools CMake extension
$ninjaDir = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja'
$env:Path = "$env:Path;$ninjaDir"
if (-not (Get-Command ninja -ErrorAction SilentlyContinue)) { throw 'ninja not found' }
Write-Host "ninja: $((Get-Command ninja).Source)"

if (-not (Test-Path (Join-Path $mote '.git'))) {
    git clone --depth 1 https://gitee.com/lin-yuwei168/mote-md.git $mote
    if ($LASTEXITCODE -ne 0) { throw 'clone mote failed' }
}
Push-Location $mote
if ((git rev-parse HEAD) -ne $moteSha) {
    git fetch --depth 1 origin $moteSha
    if ($LASTEXITCODE -ne 0) { Pop-Location; throw 'fetch mote sha failed' }
    git checkout --detach $moteSha
    if ($LASTEXITCODE -ne 0) { Pop-Location; throw 'checkout mote failed' }
}
Write-Host "mote HEAD: $(git rev-parse --short HEAD)"

if (-not (Test-Path (Join-Path $fen '.git'))) {
    git clone https://gitee.com/lin-yuwei168/fenestra.git extern\fenestra
    if ($LASTEXITCODE -ne 0) { Pop-Location; throw 'clone fenestra failed' }
}
Push-Location $fen
git checkout --detach $fenRef
if ($LASTEXITCODE -ne 0) { Pop-Location; Pop-Location; throw 'checkout fenestra pin failed' }
Write-Host "fenestra HEAD: $(git rev-parse HEAD)"
Pop-Location

# test-only version: 1.0.41 / build 901 (local acceptance chain only, never published)
Set-Content -Path VERSION.txt -Value '1.0.41'
Set-Content -Path BUILD.txt  -Value '901'
Write-Host 'VERSION.txt=1.0.41 BUILD.txt=901 (test-only)'
Pop-Location

# WebView2 SDK: reuse C:\dev\webview2sdk\pkg when valid, else fetch pinned nuget like CI
$sdk = $null
$probe = 'C:\dev\webview2sdk\pkg\build\native\include\WebView2.h'
$probeDll = 'C:\dev\webview2sdk\pkg\build\native\x64\WebView2Loader.dll'
if ((Test-Path $probe) -and (Test-Path $probeDll)) { $sdk = 'C:\dev\webview2sdk\pkg' }
if (-not $sdk) {
    $v = '1.0.4314.35'
    $sdkDir = Join-Path $root 'webview2sdk\pkg'
    $nupkg = Join-Path $root "webview2.$v.nupkg"
    if (-not (Test-Path (Join-Path $sdkDir 'build\native\include\WebView2.h'))) {
        $url = "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/$v/microsoft.web.webview2.$v.nupkg"
        Invoke-WebRequest -Uri $url -OutFile $nupkg -UseBasicParsing
        New-Item -ItemType Directory -Force $sdkDir | Out-Null
        Expand-Archive -LiteralPath $nupkg -DestinationPath $sdkDir -Force
    }
    if (-not (Test-Path (Join-Path $sdkDir 'build\native\x64\WebView2Loader.dll'))) { throw 'WebView2 SDK missing loader dll' }
    $sdk = $sdkDir
}
Write-Host "WEBVIEW2_SDK: $sdk"
Set-Content -Path (Join-Path $root 'sdk_path.txt') -Value $sdk
Write-Host 'SETUP_OK'
