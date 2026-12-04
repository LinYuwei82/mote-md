# 06_localtest.ps1 - case B prep: local test manifest (real key, URLs -> 127.0.0.1:8000) + file server
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$env:PYTHONUTF8 = '1'
$env:PYTHONIOENCODING = 'utf-8'
$root = 'C:\Users\Lin\dev\mote-fenestra-acceptance'
$mote = Join-Path $root 'mote'
$serve = Join-Path $root 'serve'
$pub = Join-Path $serve 'mote'
$upd = Join-Path $pub 'updates\stable'
$seed = Join-Path $env:USERPROFILE '.config\mote-updates\ed25519_seed.b64'
$zip = Join-Path $mote 'dist\Mote-Windows.zip'
$setup = Join-Path $mote 'dist\Mote-Setup-1.0.41.exe'

foreach ($f in @($zip, $setup, $seed, (Join-Path $mote 'tools\release\manifest_v2.py'))) {
    if (-not (Test-Path $f)) { throw "missing input: $f" }
}

New-Item -ItemType Directory -Force $upd | Out-Null
Copy-Item $zip (Join-Path $pub 'mote-1.0.41-win64-portable.zip') -Force
Copy-Item $setup (Join-Path $pub 'mote-1.0.41-win64-setup.exe') -Force

# keep the merged (prod) manifest as --prev so platforms.macos survives; windows section is replaced
$prev = Join-Path $mote 'dist\manifest.json'
$outManifest = Join-Path $upd 'manifest.json'
python (Join-Path $mote 'tools\release\manifest_v2.py') generate `
    --product mote --channel stable --platform windows `
    --version 1.0.41 --build 901 --min-os 10.0 --key-id 2026-11 `
    --base http://127.0.0.1:8000 `
    --artifact "portable=$zip" --artifact "setup=$setup" `
    --key $seed --prev $prev --out $outManifest
if ($LASTEXITCODE -ne 0) { throw "manifest_v2 generate failed: $LASTEXITCODE" }

python (Join-Path $mote 'tools\release\manifest_envelope.py') generate `
    --manifest $outManifest --out (Join-Path $upd 'manifest.sig') --key $seed
if ($LASTEXITCODE -ne 0) { throw "envelope generate failed: $LASTEXITCODE" }

# self-check: URLs + sha256/size match the served files
$py = @'
import hashlib, json, sys
from pathlib import Path
m = json.loads(Path(sys.argv[1]).read_text(encoding='utf-8'))
w = m['platforms']['windows']
print('version/build/key_id:', w.get('version'), w.get('build'), m.get('key_id'))
for role in ('portable', 'setup'):
    a = w['artifacts'][role]
    p = Path(sys.argv[2]) / a['url'].rsplit('/', 1)[1]
    data = p.read_bytes()
    h = hashlib.sha256(data).hexdigest()
    print(role, a['url'], a['size'], a['sha256'][:16], '-> file', len(data), h[:16])
    if h != a['sha256'] or len(data) != a['size']:
        raise SystemExit('FAIL: manifest vs served file mismatch for ' + role)
print('SELF_CHECK_OK')
'@
$chk = Join-Path $env:TEMP 'mote_accept_selfcheck.py'
Set-Content -Path $chk -Value $py -Encoding UTF8
python $chk $outManifest $pub
if ($LASTEXITCODE -ne 0) { throw 'self-check failed' }

# stop any stale server on 8000, then start a detached one serving $serve
Get-NetTCPConnection -LocalPort 8000 -State Listen -ErrorAction SilentlyContinue |
    ForEach-Object { Stop-Process -Id $_.OwningProcess -Force -ErrorAction SilentlyContinue }
Start-Process -WindowStyle Hidden python `
    -ArgumentList '-m','http.server','8000','--directory',$serve
Start-Sleep -Seconds 2
Invoke-WebRequest -Uri 'http://127.0.0.1:8000/mote/updates/stable/manifest.json' -UseBasicParsing -Method Head |
    ForEach-Object { Write-Host "manifest http: $($_.StatusCode)" }
Invoke-WebRequest -Uri 'http://127.0.0.1:8000/mote/mote-1.0.41-win64-setup.exe' -UseBasicParsing -Method Head |
    ForEach-Object { Write-Host "setup http: $($_.StatusCode) len=$($_.Headers['Content-Length'])" }
Write-Host 'LOCAL_SERVE_OK'
Write-Host ('MOTE_UPDATE_URL=http://127.0.0.1:8000/mote/updates/stable/manifest.json')
