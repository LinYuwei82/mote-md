# 12_d.ps1 - D组：绿色版 zip 自换（安装版客户端先关掉，只跑 portable）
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
$prev = Join-Path $mote 'dist\manifest.json'
$outManifest = Join-Path $upd 'manifest.json'
$outSig = Join-Path $upd 'manifest.sig'
$portBase = Join-Path $root 'portable'
$port = Join-Path $portBase 'Mote-Windows'

# 1) fresh portable tree from the A-case zip
Stop-Process -Name Mote -Force -ErrorAction SilentlyContinue
Start-Sleep -Seconds 2
if (Test-Path $portBase) { Remove-Item $portBase -Recurse -Force }
New-Item -ItemType Directory -Force $portBase | Out-Null
Expand-Archive $zip (Join-Path $portBase 'x') -Force
Move-Item (Join-Path $portBase 'x\Mote-Windows') $port
Remove-Item (Join-Path $portBase 'x') -Recurse -Force
$portExe = Join-Path $port 'Mote.exe'
if (-not (Test-Path $portExe)) { throw "portable exe missing: $portExe" }
Write-Host ("portable baseline: version=" + (Get-Item $portExe).VersionInfo.FileVersion `
    + " files=" + @(Get-ChildItem $port -Recurse -File).Count)

# 2) restore CLEAN 1.0.42 artifacts (C1 corrupted the served setup) and re-sign a 1.0.42+902 manifest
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
print('D_MANIFEST_CHECK_OK')
'@
$chk = Join-Path $env:TEMP 'mote_d_selfcheck.py'
Set-Content -Path $chk -Value $py -Encoding UTF8
python $chk $outManifest $pub
if ($LASTEXITCODE -ne 0) { throw 'D manifest self-check failed' }

# 3) launch the portable client with MOTE_UPDATE_URL via interactive-session task
$bat = Join-Path $env:TEMP 'mote_accept_launch_portable.cmd'
Set-Content -Path $bat -Encoding ascii -Value @"
@echo off
set MOTE_UPDATE_URL=http://127.0.0.1:8000/mote/updates/stable/manifest.json
start "" "$portExe"
"@
schtasks /create /tn MoteAcceptLaunchP /tr "cmd /c $bat" /sc once /st 00:00 /f | Out-Null
schtasks /run /tn MoteAcceptLaunchP
Start-Sleep -Seconds 6
schtasks /delete /tn MoteAcceptLaunchP /f | Out-Null
Write-Host ("procs: " + @(Get-Process Mote -ErrorAction SilentlyContinue).Count)
Write-Host 'D_READY'
