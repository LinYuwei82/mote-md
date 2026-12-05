# 15_g_prep.ps1 - G组（Windows 关于页接入框架 AboutOptions）前置准备
# 依赖：01_setup / 02_build / 03_package / 04_publish / 08_serve 已跑过（A–F 全绿态）
# 产出：$root\g\portable 全新 901 便携树；安装版回装 1.0.41+901；serve 902 清单在位校验
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$root  = 'C:\Users\Lin\dev\mote-fenestra-acceptance'
$mote  = Join-Path $root 'mote'
$gbase = Join-Path $root 'g'
$zip   = Join-Path $mote 'dist\Mote-Windows.zip'
$setup = Join-Path $mote 'dist\Mote-Setup-1.0.41.exe'
$port  = Join-Path $gbase 'portable\Mote-Windows'
$inst  = Join-Path $env:LOCALAPPDATA 'Programs\Mote'
$manifest = Join-Path $root 'serve\mote\updates\stable\manifest.json'
$sig      = Join-Path $root 'serve\mote\updates\stable\manifest.sig'

# 0) 前端产物齐全性
foreach ($f in @($zip, $setup)) {
    if (-not (Test-Path $f)) { throw "missing artifact: $f (先补跑 03_package)" }
}

# 1) 全新 901 便携树（D 组已把 $root\portable 自换成 902，G 组必须用干净目录）
Stop-Process -Name Mote -Force -ErrorAction SilentlyContinue
Start-Sleep -Seconds 2
if (Test-Path $gbase) { Remove-Item $gbase -Recurse -Force }
New-Item -ItemType Directory -Force $gbase | Out-Null
Expand-Archive $zip (Join-Path $gbase 'x') -Force
New-Item -ItemType Directory -Force (Join-Path $gbase 'portable') | Out-Null
Move-Item (Join-Path $gbase 'x\Mote-Windows') $port
Remove-Item (Join-Path $gbase 'x') -Recurse -Force
$portExe = Join-Path $port 'Mote.exe'
if (-not (Test-Path $portExe)) { throw "portable exe missing: $portExe" }
Write-Host ("portable(901): version=" + (Get-Item $portExe).VersionInfo.FileVersion)

# 2) 安装版必须是 1.0.41（B 组升级链可能把它换成 1.0.42，G1/G2 需要 901 基线）
$instExe = Join-Path $inst 'Mote.exe'
$instVer = if (Test-Path $instExe) { (Get-Item $instExe).VersionInfo.FileVersion } else { '' }
if ($instVer -notlike '1.0.41*') {
    Write-Host "installed copy is '$instVer', reinstalling 1.0.41 setup..."
    Start-Process $setup -ArgumentList '/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART' -Wait
    $instVer = (Get-Item $instExe).VersionInfo.FileVersion
}
if ($instVer -notlike '1.0.41*') { throw "installed copy not 1.0.41: $instVer" }
Write-Host "installed(901): version=$instVer"

# 3) 旧壳回归产物：02 的 build 顶层目录里 Mote.exe（legacy 壳，含 about_dialog）
#    精确路径，勿递归找最新——build 树里有 Fenestra 产物的 Mote.exe 暂存副本
$legacy = Join-Path $mote 'build\windows\Mote.exe'
if (-not (Test-Path $legacy)) { throw "legacy Mote.exe not found at $legacy (先补跑 02_build)" }
$legacyU = [Text.Encoding]::Unicode.GetString([IO.File]::ReadAllBytes($legacy))
if ($legacyU -notmatch 'MoteAboutDialog') { throw "build\windows\Mote.exe is not the old shell: $legacy" }
Write-Host ("legacy exe: " + $legacy + " version=" + (Get-Item $legacy).VersionInfo.FileVersion + " marker=MoteAboutDialog")

# 4) serve 侧 902 清单 + 信封仍在（G2 的「有新版本」数据源）
if (-not (Test-Path $manifest)) { throw "serve manifest missing: $manifest (先补跑 04_publish)" }
if (-not (Test-Path $sig)) { throw "serve envelope missing: $sig" }
$listener = Get-NetTCPConnection -LocalPort 8000 -State Listen -EA SilentlyContinue
if (-not $listener) { Write-Host 'WARN: 127.0.0.1:8000 未监听 —— 执行前先跑 serve_accept.bat 或 08_serve.ps1' }

Write-Host 'G_PREP_OK'
