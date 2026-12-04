# 08b_verify.ps1
$ErrorActionPreference = 'Continue'
foreach ($u in @(
    'http://127.0.0.1:8000/mote/updates/stable/manifest.json',
    'http://127.0.0.1:8000/mote/mote-1.0.41-win64-setup.exe',
    'http://127.0.0.1:8000/mote/mote-1.0.41-win64-portable.zip',
    'http://127.0.0.1:8000/mote/updates/stable/manifest.sig'
)) {
    try {
        $r = Invoke-WebRequest $u -UseBasicParsing -Method Head -TimeoutSec 8
        $len = $r.Headers['Content-Length']
        Write-Host "$($r.StatusCode) $u len=$len"
    } catch {
        Write-Host "FAIL $u : $($_.Exception.Message)"
    }
}
