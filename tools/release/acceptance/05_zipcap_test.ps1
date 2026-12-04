# 05_zipcap_test.ps1 - verify shell-form zip target (T1 auto-fenestra / T2 explicit override / T3 legacy)
$ErrorActionPreference = 'Stop'
$root  = 'C:\Users\Lin\dev\mote-fenestra-acceptance'
$mote  = Join-Path $root 'mote'
$vsPath = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools'

Import-Module (Join-Path $vsPath 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vsPath -DevCmdArguments '-arch=x64' -SkipAutomaticLocation
Set-Location $mote

$env:WEBVIEW2_SDK = (Get-Content (Join-Path $root 'sdk_path.txt') -Raw).Trim()

# T1: fenestra build dir, auto target 2.5 MB -> pass
./tools/package/package_windows.ps1 -SkipBuild -SourceExe MoteFenestraWin.exe -Build 901
if ($LASTEXITCODE -ne 0) { throw "T1 expected pass, got $LASTEXITCODE" }
Write-Host 'T1_PASS'

# T2: explicit tighter target 2.2 MB -> must fail (message carries form + bytes)
./tools/package/package_windows.ps1 -SkipBuild -SourceExe MoteFenestraWin.exe -Build 901 -ZipTargetMB 2.1
if ($LASTEXITCODE -eq 0) { throw 'T2 expected failure, but passed' }
Write-Host 'T2_FAIL_AS_EXPECTED'

# T3: legacy branch end-to-end with a fake build dir (OFF cache + real Mote.exe)
$fake = Join-Path $root 'fake-legacy-build'
Remove-Item $fake -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force "$fake\web", "$fake\fonts" | Out-Null
Copy-Item (Join-Path $mote 'build\windows\Mote.exe') $fake
Copy-Item (Join-Path $mote 'build\windows\web\*') "$fake\web" -Recurse
Copy-Item (Join-Path $mote 'build\windows\fonts\*') "$fake\fonts" -Recurse
Set-Content -Path (Join-Path $fake 'CMakeCache.txt') -Value "MOTE_FENESTRA_SHELL:BOOL=OFF`nMOTE_BUILD:STRING=901"
./tools/package/package_windows.ps1 -SkipBuild -BuildDir $fake -OutName Mote-LegacyCheck -Build 901
if ($LASTEXITCODE -ne 0) { throw 'T3 legacy path (2 MB target) expected pass' }
Write-Host 'T3_PASS'
Write-Host 'ZIPCAP_OK'
