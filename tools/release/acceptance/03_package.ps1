# 03_package.ps1 - portable zip + installer from the fenestra build dir
$ErrorActionPreference = 'Stop'
$root  = 'C:\Users\Lin\dev\mote-fenestra-acceptance'
$mote  = Join-Path $root 'mote'
$vsPath = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools'

Import-Module (Join-Path $vsPath 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vsPath -DevCmdArguments '-arch=x64' -SkipAutomaticLocation
Set-Location $mote

$env:WEBVIEW2_SDK = (Get-Content (Join-Path $root 'sdk_path.txt') -Raw).Trim()

# SkipBuild: reuse build/windows from 02 (already has MOTE_FENESTRA_SHELL=ON in cache)
./tools/package/package_windows.ps1 -SkipBuild -SourceExe MoteFenestraWin.exe -Build 901
if ($LASTEXITCODE -ne 0) { throw "package_windows failed: $LASTEXITCODE" }

./packaging/build_installer.ps1
if ($LASTEXITCODE -ne 0) { throw "build_installer failed: $LASTEXITCODE" }

Write-Host 'dist contents:'
Get-ChildItem (Join-Path $mote 'dist') | ForEach-Object { Write-Host ("  {0}  {1:N0}" -f $_.Name, $_.Length) }
Write-Host 'PACKAGE_OK'
