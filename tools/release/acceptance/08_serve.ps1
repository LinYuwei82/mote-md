# 08_serve.ps1 - restart the file server DETACHED (schtasks; ssh child trees get killed on session close)
$ErrorActionPreference = 'Stop'
$serve = 'C:\Users\Lin\dev\mote-fenestra-acceptance\serve'
$pythonw = (Get-Command pythonw.exe -ErrorAction SilentlyContinue).Source
if (-not $pythonw) { $pythonw = (Get-Command python.exe).Source -replace 'python.exe$', 'pythonw.exe' }
if (-not (Test-Path $pythonw)) { throw "pythonw not found (tried: $pythonw)" }

# clean leftover server procs on 8000
Get-NetTCPConnection -LocalPort 8000 -State Listen -EA SilentlyContinue |
    ForEach-Object { Stop-Process -Id $_.OwningProcess -Force -EA SilentlyContinue }

schtasks /create /tn MoteAcceptServe /tr "`"$pythonw`" -m http.server 8000 --directory $serve" /sc once /st 00:00 /f | Out-Null
schtasks /run /tn MoteAcceptServe
Start-Sleep -Seconds 3

foreach ($u in @(
    'http://127.0.0.1:8000/mote/updates/stable/manifest.json',
    'http://127.0.0.1:8000/mote/mote-1.0.41-win64-portable.zip',
    'http://127.0.0.1:8000/mote/mote-1.0.41-win64-setup.exe',
    'http://127.0.0.1:8000/mote/updates/stable/manifest.sig'
)) {
    $r = Invoke-WebRequest $u -UseBasicParsing -Method Head -TimeoutSec 5
    Write-Host "$($r.StatusCode) $u len=$($r.Headers['Content-Length'])"
}
Write-Host 'SERVE_RESTARTED'
