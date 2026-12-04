# 17_g_probe.ps1 - G组窗口探针：枚举 Mote 进程顶层窗口并给出框架/旧壳关于窗断言
# 用途：G1(存在性) / G3(重复打开后框架关于窗应恒为 1 个) / G5(失败态时窗口仍存活不卡死) / G6(旧壳类名回归)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8

if (-not ('WinProbe' -as [type])) {
Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

public class WinProbe {
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr l);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] static extern int GetClassName(IntPtr h, StringBuilder s, int m);
    [DllImport("user32.dll")] static extern int GetWindowText(IntPtr h, StringBuilder s, int m);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] static extern int GetWindowLong(IntPtr h, int i);
    delegate bool EnumProc(IntPtr h, IntPtr l);

    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }

    public class Row { public IntPtr Hwnd; public uint Pid; public string Class; public string Title;
                       public int W; public int H; public bool ThickFrame; }

    public static List<Row> TopWindows(uint[] pids) {
        var set = new HashSet<uint>(pids);
        var outRows = new List<Row>();
        EnumWindows((h, l) => {
            uint pid; GetWindowThreadProcessId(h, out pid);
            if (!set.Contains(pid) || !IsWindowVisible(h)) return true;
            var cls = new StringBuilder(256); GetClassName(h, cls, 256);
            var ttl = new StringBuilder(512); GetWindowText(h, ttl, 512);
            RECT r; GetWindowRect(h, out r);
            const int GWL_STYLE = -16; const int WS_THICKFRAME = 0x00080000;
            outRows.Add(new Row { Hwnd = h, Pid = pid, Class = cls.ToString(), Title = ttl.ToString(),
                W = r.R - r.L, H = r.B - r.T,
                ThickFrame = (GetWindowLong(h, GWL_STYLE) & WS_THICKFRAME) != 0 });
            return true;
        }, IntPtr.Zero);
        return outRows;
    }
}
'@
}

$procs = @(Get-Process Mote -EA SilentlyContinue)
if ($procs.Count -eq 0) { Write-Host 'NO_MOTE_PROCESS'; exit 1 }
$pids = @($procs | ForEach-Object { [uint32]$_.Id })
$rows = [WinProbe]::TopWindows($pids)

Write-Host ("processes: " + (($procs | ForEach-Object { "$($_.Id):$($_.Path)" }) -join ' | '))
Write-Host '--- visible top-level windows ---'
foreach ($w in $rows) {
    Write-Host ("pid=" + $w.Pid + " class=" + $w.Class + " title=[" + $w.Title + "] " +
                "size=" + $w.W + "x" + $w.H + " thick=" + $w.ThickFrame)
}

# --- 断言段 ---
$fwAbout = @($rows | Where-Object { $_.Class -eq 'FenestraWindow' -and $_.Title -eq '关于 Mote' })
$legacyAbout = @($rows | Where-Object { $_.Class -eq 'MoteAboutDialog' })
$main = @($rows | Where-Object { $_.Class -eq 'FenestraWindow' -and $_.Title -ne '关于 Mote' })

Write-Host ("FRAMEWORK_ABOUT_COUNT=" + $fwAbout.Count)
Write-Host ("LEGACY_ABOUT_COUNT=" + $legacyAbout.Count)
if ($fwAbout.Count -ge 1) {
    $a = $fwAbout[0]
    Write-Host ("FRAMEWORK_ABOUT_SIZE=" + $a.W + "x" + $a.H + " (期望 560x680) THICK=" + $a.ThickFrame + " (期望 False)")
}
if ($legacyAbout.Count -ge 1) {
    Write-Host ("LEGACY_ABOUT_TITLE=[" + $legacyAbout[0].Title + "]")
}
Write-Host ("MAIN_FENESTRA_WINDOWS=" + $main.Count + " titles=[" + (($main | ForEach-Object { $_.Title }) -join ' ;; ') + "]")
Write-Host 'G_PROBE_DONE'
