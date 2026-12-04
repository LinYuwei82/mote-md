# 02_build.ps1 - configure + full build + 3 unit tests in VS dev env (case A prerequisite)
$ErrorActionPreference = 'Stop'
$root  = 'C:\Users\Lin\dev\mote-fenestra-acceptance'
$mote  = Join-Path $root 'mote'
$vsPath = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools'

Import-Module (Join-Path $vsPath 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vsPath -DevCmdArguments '-arch=x64' -SkipAutomaticLocation
Set-Location $mote

$env:WEBVIEW2_SDK = (Get-Content (Join-Path $root 'sdk_path.txt') -Raw).Trim()
Write-Host "WEBVIEW2_SDK=$env:WEBVIEW2_SDK"

# test-only build number, same flag set as release-windows.yml (MOTE_RELEASE_BUILD=ON)
cmake -S native --preset windows-release -DMOTE_BUILD=901 -DMOTE_RELEASE_BUILD=ON `
    -DMOTE_FENESTRA_SHELL=ON -DMOTE_FENESTRA_ROOT="$mote\extern\fenestra"
if ($LASTEXITCODE -ne 0) { throw 'cmake configure failed' }

$cache = Get-Content build/windows/CMakeCache.txt -Raw
$stamp = [regex]::Match($cache, 'MOTE_BUILD:[A-Z]+=(\d+)').Groups[1].Value
Write-Host "cache MOTE_BUILD=$stamp"
if ($stamp -ne '901') { throw "MOTE_BUILD not in cache: '$stamp'" }

cmake --build build/windows
if ($LASTEXITCODE -ne 0) { throw 'cmake build failed' }

ctest --test-dir build/windows -R "^(mote_core_tests|win_encoding_tests|update_fenestra_tests)$" --output-on-failure
if ($LASTEXITCODE -ne 0) { throw 'ctest failed' }

Write-Host 'BUILD_OK'
