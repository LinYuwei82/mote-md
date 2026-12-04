# 08c_serve_console.ps1 - pythonw logs to stderr (None) -> every request resets; use console python.exe instead
$ErrorActionPreference = 'Stop'
$serve = 'C:\Users\Lin\dev\mote-fenestra-acceptance\serve'
$python = 'C:\Program Files\Python315\python.exe'

# stop the broken pythonw server + its supervisor task
schtasks /end /tn MoteAcceptServe 2>$null
Get-NetTCPConnection -LocalPort 8000 -State Listen -EA SilentlyContinue |
    ForEach-Object { Stop-Process -Id $_.OwningProcess -Force -EA SilentlyContinue }
Start-Sleep -Seconds 1

schtasks /delete /tn MoteAcceptServe /f | Out-Null
schtasks /create /tn MoteAcceptServe /tr "`"$python`" -m http.server 8000 --directory $serve" /sc once /st 00:00 /f | Out-Null
schtasks /run /tn MoteAcceptServe
Start-Sleep -Seconds 4

$fail = 0
foreach ($u in @(
    'http://127.0.0.1:8000/mote/updates/stable/manifest.json',
    'http://127.0.0.1:8000/mote/mote-1.0.41-win64-setup.exe',
    'http://127.0.0.1:8000/mote/mote-1.0.41-win64-portable.zip',
    'http://127.0.0.1:8000/mote/updates/stable/manifest.sig'
)) {
    try {
        $r = Invoke-WebRequest $u -UseBasicParsing -Method Head -TimeoutSec 8
        Write-Host "$($r.StatusCode) $u len=$($r.Headers['Content-Length'])"
    } catch {
        Write-Host "FAIL $u : $($_.Exception.Message)"
        $fail++
    }
}
if ($fail -gt 0) { throw "SERVE_BAD: $fail endpoints failed" }
Write-Host 'SERVE_OK_CONSOLE'
