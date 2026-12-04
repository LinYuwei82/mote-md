# 14_e_prep.ps1 - launch INSTALLED fenestra client (no MOTE_UPDATE_URL) + E preflight evidence
$ErrorActionPreference = 'Stop'
$bat = Join-Path $env:TEMP 'mote_accept_launch_installed.cmd'
Set-Content -Path $bat -Encoding ascii -Value @'
@echo off
start "" "%LOCALAPPDATA%\Programs\Mote\Mote.exe"
'@
Stop-Process -Name Mote -Force -ErrorAction SilentlyContinue
Start-Sleep -Seconds 2
schtasks /create /tn MoteAcceptLaunchE /tr "cmd /c $bat" /sc once /st 00:00 /f | Out-Null
schtasks /run /tn MoteAcceptLaunchE
Start-Sleep -Seconds 6
schtasks /delete /tn MoteAcceptLaunchE /f | Out-Null
Get-Process Mote -EA SilentlyContinue | Select-Object Id, Path | Format-List

# .md association registry evidence
$md = Get-ItemProperty 'Registry::HKEY_CLASSES_ROOT\.md' -EA SilentlyContinue
Write-Host ('.md default ProgID: ' + $md.'(default)')
$prog = Get-ItemProperty 'Registry::HKEY_CLASSES_ROOT\Mote.md\shell\open\command' -EA SilentlyContinue
Write-Host ('Mote.md open command: ' + $prog.'(default)')

# fresh test file on desktop for the double-click item
$desk = [Environment]::GetFolderPath('Desktop')
$testMd = Join-Path $desk 'E-smoke-test.md'
Set-Content -Path $testMd -Encoding UTF8 -Value @(
    '# E smoke test',
    '',
    '- bold **text** and `inline` code',
    '- list item 1 / list item 2',
    '',
    'Use this file for drag-drop and PDF export checks.'
)
Write-Host ("test file: $testMd")
Write-Host 'E_PREP_OK'
