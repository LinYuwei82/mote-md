# 11_c.ps1 - C组负样本：c1 坏SHA256 / c2 篡改清单 / restore 还原(供C3+F)
param([Parameter(Mandatory=$true)][ValidateSet('c1','c2','restore')]$Case)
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
$backup = Join-Path $root 'serve_backup_b'
$zip = Join-Path $mote 'dist\Mote-Windows.zip'
$setup = Join-Path $mote 'dist\Mote-Setup-1.0.41.exe'
$prev = Join-Path $mote 'dist\manifest.json'
$outManifest = Join-Path $upd 'manifest.json'
$outSig = Join-Path $upd 'manifest.sig'

function BackupB {
    if (-not (Test-Path $backup)) {
        New-Item -ItemType Directory -Force $backup | Out-Null
        Copy-Item $outManifest (Join-Path $backup 'manifest.json')
        Copy-Item $outSig (Join-Path $backup 'manifest.sig')
        Write-Host "backed up B manifest+sig -> $backup"
    }
}

if ($Case -eq 'c1') {
    BackupB
    Copy-Item $zip (Join-Path $pub 'mote-1.0.42-win64-portable.zip') -Force
    Copy-Item $setup (Join-Path $pub 'mote-1.0.42-win64-setup.exe') -Force
    python (Join-Path $mote 'tools\release\manifest_v2.py') generate `
        --product mote --channel stable --platform windows `
        --version 1.0.42 --build 902 --min-os 10.0 --key-id 2026-11 `
        --base http://127.0.0.1:8000 `
        --artifact "portable=$zip" --artifact "setup=$setup" `
        --key $seed --prev $prev --out $outManifest
    if ($LASTEXITCODE -ne 0) { throw "manifest_v2 generate failed: $LASTEXITCODE" }
    python (Join-Path $mote 'tools\release\manifest_envelope.py') generate `
        --manifest $outManifest --out $outSig --key $seed
    if ($LASTEXITCODE -ne 0) { throw "envelope generate failed: $LASTEXITCODE" }

    # self-check BEFORE corruption (manifest must match clean served bytes)
    $py = @'
import hashlib, json, sys
from pathlib import Path
m = json.loads(Path(sys.argv[1]).read_text(encoding='utf-8'))
w = m['platforms']['windows']
print('version/build:', w.get('version'), w.get('build'))
for role in ('portable', 'setup'):
    a = w['artifacts'][role]
    p = Path(sys.argv[2]) / a['url'].rsplit('/', 1)[1]
    data = p.read_bytes()
    h = hashlib.sha256(data).hexdigest()
    if h != a['sha256'] or len(data) != a['size']:
        raise SystemExit('FAIL: manifest vs served file mismatch for ' + role)
print('PRE_CORRUPT_CHECK_OK')
'@
    $chk = Join-Path $env:TEMP 'mote_c_selfcheck.py'
    Set-Content -Path $chk -Value $py -Encoding UTF8
    python $chk $outManifest $pub
    if ($LASTEXITCODE -ne 0) { throw 'pre-corrupt self-check failed' }

    # corrupt served setup.exe: flip one middle byte (size stays identical -> pure SHA256 path)
    $servedSetup = Join-Path $pub 'mote-1.0.42-win64-setup.exe'
    $fs = [IO.File]::Open($servedSetup, 'Open', 'ReadWrite')
    $mid = [int64]($fs.Length / 2)
    $fs.Position = $mid
    $b = $fs.ReadByte()
    $fs.Position = $mid
    $fs.WriteByte($b -bxor 0xFF)
    $fs.Close()
    $clean = (Get-FileHash $setup -Algorithm SHA256).Hash.ToLower()
    $dirty = (Get-FileHash $servedSetup -Algorithm SHA256).Hash.ToLower()
    Write-Host "clean=$clean"
    Write-Host "served=$dirty"
    if ($clean -eq $dirty) { throw 'byte flip did not change the hash' }
    Write-Host 'C1_READY (setup served bytes corrupted; manifest signed against clean)'
}

if ($Case -eq 'c2') {
    # tamper the served manifest AFTER signing: version bump in text, signature left stale
    $t = Get-Content $outManifest -Raw
    if ($t -notmatch '1\.0\.42') { throw 'expected a 1.0.42 manifest to tamper; run c1 first' }
    $t2 = $t -replace '1\.0\.42', '1.0.43'
    Set-Content -Path $outManifest -Value $t2 -Encoding UTF8 -NoNewline
    Write-Host 'C2_READY (manifest text tampered 1.0.42->1.0.43, signature stale)'
}

if ($Case -eq 'restore') {
    Copy-Item (Join-Path $backup 'manifest.json') $outManifest -Force
    # C3 evidence: leave manifest.sig OUT of the http root entirely
    Remove-Item $outSig -Force -ErrorAction SilentlyContinue
    Write-Host 'RESTORE_DONE (B manifest back; manifest.sig removed for C3)'
}
