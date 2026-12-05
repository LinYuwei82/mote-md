# 16_g_launch.ps1 - G组启动器：按形态/更新源场景拉起一个 Mote 实例（用户会话经 schtasks）
# 用法示例：
#   .\16_g_launch.ps1 -Target portable  -Update local    # G1/G2：便携版 + 本地 902 清单
#   .\16_g_launch.ps1 -Target installed -Update local    # G1：安装版形态文案
#   .\16_g_launch.ps1 -Target portable  -Update dead -ResetCheckState  # G5：断网负例 + 未检查态
#   .\16_g_launch.ps1 -Target legacy                     # G6：旧壳手写关于对话框回归
param(
    [ValidateSet('portable', 'installed', 'legacy')] [string] $Target = 'portable',
    [ValidateSet('local', 'dead', 'default')]        [string] $Update = 'default',
    [switch] $ResetCheckState
)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$root = 'C:\Users\Lin\dev\mote-fenestra-acceptance'
$mote = Join-Path $root 'mote'

$exe = switch ($Target) {
    'portable'  { Join-Path $root 'g\portable\Mote-Windows\Mote.exe' }
    'installed' { Join-Path $env:LOCALAPPDATA 'Programs\Mote\Mote.exe' }
    # 旧壳真身 = CMake 顶层产物（同 package_windows 的 Join-Path $BuildDir $SourceExe 约定）；
    # 不可递归找最新：build 树里存在 Fenestra 产物的 Mote.exe 暂存副本，会误启 Fenestra 壳。
    'legacy'    { Join-Path $mote 'build\windows\Mote.exe' }
}
if (-not $exe -or -not (Test-Path $exe)) { throw "exe not found for target=$Target : $exe" }

# legacy 形态内容校验：旧壳编入了 about_dialog 的窗口类名字面量，Fenestra 目标已移出该源
if ($Target -eq 'legacy') {
    $u16 = [Text.Encoding]::Unicode.GetString([IO.File]::ReadAllBytes($exe))
    if ($u16 -notmatch 'MoteAboutDialog') { throw "legacy exe is not the old shell (no MoteAboutDialog marker): $exe" }
    Write-Host "legacy shell marker OK"
}

$envLine = "set MOTE_LOG=C:\Users\Lin\mote_native.log"
switch ($Update) {
    'local' { $envLine += "`r`nset MOTE_UPDATE_URL=http://127.0.0.1:8000/mote/updates/stable/manifest.json" }
    'dead'  { $envLine += "`r`nset MOTE_UPDATE_URL=http://127.0.0.1:9/mote/updates/stable/manifest.json" }
}

# 清「已检查」记录 → 关于页初始态回到未检查（保留 InstallId 分桶标识）
if ($ResetCheckState) {
    $reg = 'HKCU:\Software\Mote'
    foreach ($v in @('LastUpdateCheck', 'SkippedUpdateVersion')) {
        if (Test-Path $reg) { Remove-ItemProperty -Path $reg -Name $v -EA SilentlyContinue }
    }
    Write-Host "reset check state: $reg (LastUpdateCheck/SkippedUpdateVersion cleared)"
}

Stop-Process -Name Mote -Force -ErrorAction SilentlyContinue
Start-Sleep -Seconds 2

$bat = Join-Path $env:TEMP 'mote_g_launch.cmd'
Set-Content -Path $bat -Encoding ascii -Value @"
@echo off
$envLine
start "" "$exe"
"@
$task = 'MoteAcceptGLaunch'
schtasks /create /tn $task /tr "cmd /c $bat" /sc once /st 00:00 /f | Out-Null
schtasks /run /tn $task

# 等主窗口（进程存在即可，窗口断言交给 17_g_probe）
$deadline = (Get-Date).AddSeconds(25)
$p = $null
while ((Get-Date) -lt $deadline) {
    $p = Get-Process Mote -EA SilentlyContinue | Where-Object { $_.Path -eq $exe } | Select-Object -First 1
    if ($p) { break }
    Start-Sleep -Milliseconds 800
}
schtasks /delete /tn $task /f | Out-Null
if (-not $p) { throw "process not up: $exe" }
Write-Host ("pid=" + $p.Id + " path=" + $p.Path)
Write-Host "G_LAUNCH_OK target=$Target update=$Update"
