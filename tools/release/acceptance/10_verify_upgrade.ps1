# 10_verify_upgrade.ps1 - B组后置校验：装后壳形态
$ErrorActionPreference = 'Continue'
$dir = "$env:LOCALAPPDATA\Programs\Mote"
$exe = Join-Path $dir 'Mote.exe'
$vi = (Get-Item $exe).VersionInfo
Write-Host "exe version=$($vi.FileVersion) product=$($vi.ProductVersion)"

$loader = Join-Path $dir 'WebView2Loader.dll'
Write-Host ("loader present=" + (Test-Path $loader) + " size=" + $(if (Test-Path $loader) { (Get-Item $loader).Length } else { 0 }))

# import table check
$dumpbin = Get-ChildItem 'C:\Program Files (x86)\Microsoft Visual Studio\2022' -Recurse -Filter dumpbin.exe -EA SilentlyContinue |
    Where-Object { $_.FullName -like '*Hostx64\x64*' } | Select-Object -First 1
if ($dumpbin) {
    $deps = (& $dumpbin.FullName /dependents $exe | Out-String)
    $has = $deps -match 'WebView2Loader.dll'
    Write-Host "import WebView2Loader=$has"
} else { Write-Host 'dumpbin not found (skip import check)' }

# build stamp 901 in installed exe bytes
$bytes = [IO.File]::ReadAllBytes($exe)
$ascii = [Text.Encoding]::ASCII.GetString($bytes)
$m = [regex]::Matches($ascii, '901')
Write-Host ("stamp scan: '901' occurrences=" + $m.Count)
$mote = [regex]::Match($ascii, 'mote[/\\.-]*901|901[/\\.-]*mote')
Write-Host ("stamp pair match=" + ($mote.Success))

# running process
Get-Process Mote -EA SilentlyContinue | Select-Object Id, @{n='Path';e={$_.Path}} | Format-Table

# HKCU last update check
$v = (Get-ItemProperty 'HKCU:\Software\LinYuwei\Mote' -EA SilentlyContinue).LastUpdateCheck
$dt = if ($v) { [DateTimeOffset]::FromUnixTimeSeconds([int64]$v).LocalDateTime } else { 'none' }
Write-Host "LastUpdateCheck=$v ($dt)"
