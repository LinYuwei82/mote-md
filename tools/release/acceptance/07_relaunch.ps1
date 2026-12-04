# 07_relaunch.ps1 - kill stale Mote, relaunch via scheduled task so the window lands on the interactive desktop
$ErrorActionPreference = 'Stop'
$bat = Join-Path $env:TEMP 'mote_accept_launch.cmd'
Set-Content -Path $bat -Encoding ascii -Value @'
@echo off
set MOTE_UPDATE_URL=http://127.0.0.1:8000/mote/updates/stable/manifest.json
start "" "%LOCALAPPDATA%\Programs\Mote\Mote.exe"
'@

Stop-Process -Name Mote -Force -ErrorAction SilentlyContinue
Start-Sleep -Seconds 2

schtasks /create /tn MoteAcceptLaunch /tr "cmd /c `"$bat`"" /sc once /st 00:00 /f | Out-Null
schtasks /run /tn MoteAcceptLaunch
Start-Sleep -Seconds 6
schtasks /delete /tn MoteAcceptLaunch /f | Out-Null

"procs: $(@(Get-Process Mote -ErrorAction SilentlyContinue).Count)"
Write-Host 'RELAUNCH_OK'
