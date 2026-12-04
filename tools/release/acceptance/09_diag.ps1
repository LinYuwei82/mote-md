# 09_diag.ps1 - why did the serve task not listen?
$ErrorActionPreference = 'Continue'
schtasks /query /tn MoteAcceptServe /fo LIST /v | Select-String -Pattern 'Last Run Time|Last Result|Status|Task To Run'
Write-Host '--- procs ---'
Get-Process python, cmd -ErrorAction SilentlyContinue | Select-Object Id, ProcessName, StartTime | Format-Table
Write-Host '--- port 8000 ---'
Get-NetTCPConnection -LocalPort 8000 -ErrorAction SilentlyContinue | Format-Table State, OwningProcess
Write-Host '--- bat content ---'
Get-Content C:\Users\Lin\dev\serve_accept.bat
Write-Host '--- direct run test (2s) ---'
$p = Start-Process 'C:\Program Files\Python315\python.exe' -ArgumentList '-m','http.server','8000','--directory','C:\Users\Lin\dev\mote-fenestra-acceptance\serve' -PassThru -WindowStyle Hidden
Start-Sleep -Seconds 2
try {
    $r = Invoke-WebRequest 'http://127.0.0.1:8000/mote/updates/stable/manifest.json' -UseBasicParsing -Method Head -TimeoutSec 5
    Write-Host "DIRECT_OK $($r.StatusCode) len=$($r.Headers['Content-Length'])"
} catch {
    Write-Host "DIRECT_FAIL: $($_.Exception.Message)"
}
Write-Host ("direct proc hasExited=" + $p.HasExited + " exit=" + $(if ($p.HasExited) { $p.ExitCode } else { 'n/a' }))
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
