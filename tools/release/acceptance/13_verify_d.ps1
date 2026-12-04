# 13_verify_d.ps1 - D组整树替换校验
$ErrorActionPreference = 'Continue'
$port = 'C:\Users\Lin\dev\mote-fenestra-acceptance\portable\Mote-Windows'
$dist = 'C:\Users\Lin\dev\mote-fenestra-acceptance\mote\dist\Mote-Windows'

function TreeHashes($base) {
    $map = @{}
    Get-ChildItem $base -Recurse -File | ForEach-Object {
        $rel = $_.FullName.Substring($base.Length).TrimStart('\')
        $map[$rel] = (Get-FileHash $_.FullName -Algorithm SHA256).Hash
    }
    $map
}

$distH = TreeHashes $dist
$portH = TreeHashes $port
Write-Host ("dist files=" + $distH.Count + " portable files=" + $portH.Count)

$missing = @($distH.Keys | Where-Object { -not $portH.ContainsKey($_) })
$diff    = @($distH.Keys | Where-Object { $portH.ContainsKey($_) -and $portH[$_] -ne $distH[$_] })
$extra   = @($portH.Keys | Where-Object { -not $distH.ContainsKey($_) })
Write-Host ("missing=" + ($missing -join ';'))
Write-Host ("hashdiff=" + ($diff -join ';'))
Write-Host ("extra=" + ($extra -join ';'))
if (-not $missing -and -not $diff -and -not $extra) { Write-Host 'TREE_IDENTICAL' }

Write-Host ('exe hash match dist exe: ' + ($portH['Mote.exe'] -eq $distH['Mote.exe']))
Write-Host ('loader: ' + $portH['WebView2Loader.dll'] + ' == dist: ' + ($portH['WebView2Loader.dll'] -eq $distH['WebView2Loader.dll']))

# swap recency: newest+oldest mtime in tree
$times = Get-ChildItem $port -Recurse -File | Sort-Object LastWriteTime
Write-Host ('oldest mtime: ' + $times[0].LastWriteTime + '  newest mtime: ' + $times[-1].LastWriteTime)

# leftover directories from the swap beside the tree
Get-ChildItem 'C:\Users\Lin\dev\mote-fenestra-acceptance\portable' -Directory | Select-Object Name, LastWriteTime | Format-Table

# temp residue
Get-ChildItem "$env:TEMP\Mote-update" -EA SilentlyContinue | Select-Object Name, Length, LastWriteTime | Format-Table

# running process from portable path
Get-Process Mote -EA SilentlyContinue | Select-Object Id, Path, StartTime | Format-List
