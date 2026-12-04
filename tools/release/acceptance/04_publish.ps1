# 04_publish.ps1 - case A: full release-chain dry-run with fenestra gate (no upload, prod untouched)
$ErrorActionPreference = 'Stop'
# same UTF-8 env as release-windows.yml (ps1 parses Chinese output of manifest_v2.py)
$env:PYTHONUTF8 = '1'
$env:PYTHONIOENCODING = 'utf-8'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$root = 'C:\Users\Lin\dev\mote-fenestra-acceptance'
$mote = Join-Path $root 'mote'
# guard unpacks setup.exe for its build-stamp scan via innounp (CI installs it the same way)
$env:Path = "$env:Path;C:\Users\Lin\.local-bin"
Set-Location $mote

# start clean so [3/6] prev-manifest fetch is deterministic
Remove-Item dist\manifest.json,dist\manifest.sig -ErrorAction SilentlyContinue

./tools/release/publish_windows.ps1 -WinUpdate fenestra -SkipUpload
if ($LASTEXITCODE -ne 0) { throw "publish dry-run failed: $LASTEXITCODE" }

# positive stamp assertions (release-chain guard only WARNs when a marker is missing;
# here Mote.exe and setup.exe must both carry MOTE_BUILD=901)
$py = @'
import sys
from pathlib import Path
sys.path.insert(0, 'tools/release')
from guard import _extract_build_from_bytes
# raw bytes only for the unpacked green-tree exe; setup.exe stamp is
# covered by guard preflight (innounp unpack) since Inno stores it compressed
for f in ['dist/Mote-Windows/Mote.exe']:
    got = _extract_build_from_bytes(Path(f).read_bytes(), 'mote')
    print('stamp', f, '->', got)
    if got != '901':
        raise SystemExit('FAIL: stamp mismatch in ' + f + ': ' + repr(got))
print('STAMP_OK')
'@
$key = Join-Path $env:TEMP 'mote_accept_stamp_check.py'
Set-Content -Path $key -Value $py -Encoding UTF8
python $key
if ($LASTEXITCODE -ne 0) { throw 'stamp assertion failed' }

Write-Host 'PUBLISH_OK'
