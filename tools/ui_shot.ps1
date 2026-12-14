# ============================================================================
#  ui_shot.ps1 - capture a screenshot of a process's largest visible window
#
#  usage: pwsh -File ui_shot.ps1 -ProcessId 1234 -Out D:\path\shot.png [-Maximize]
#
#  Note on DPI: this machine runs at 175% scaling, so the same window reports
#  1254x857 (virtualized) or 2194x1499 (physical) depending on the caller's DPI
#  awareness. PrintWindow always paints in physical pixels, so the script forces
#  per-monitor-v2 awareness first; otherwise the bitmap would be created too
#  small and the capture would come back cropped.
#
#  ASCII only on purpose: Windows PowerShell parses .ps1 as ANSI by default,
#  so non-ASCII comments here would corrupt the embedded C# source.
# ============================================================================
param(
    [Parameter(Mandatory = $true)][int]$ProcessId,
    [Parameter(Mandatory = $true)][string]$Out,
    [switch]$Maximize
)

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

public class WinApi {
    public delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);

    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumWindowsProc cb, IntPtr lParam);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint pid);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern int GetWindowText(IntPtr hWnd, StringBuilder s, int max);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hWnd, IntPtr hdc, uint flags);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT r);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hWnd, int cmd);
    [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr ctx);
    [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr ctx);

    public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }

    public static List<IntPtr> Handles = new List<IntPtr>();
    public static List<string> Titles = new List<string>();

    public static bool Collect(IntPtr hWnd, IntPtr lParam) {
        uint pid;
        GetWindowThreadProcessId(hWnd, out pid);
        if (pid == TargetPid && IsWindowVisible(hWnd)) {
            StringBuilder sb = new StringBuilder(512);
            GetWindowText(hWnd, sb, sb.Capacity);
            Handles.Add(hWnd);
            Titles.Add(sb.ToString());
        }
        return true;
    }

    public static uint TargetPid = 0;

    public static int Gather(uint targetPid) {
        Handles.Clear();
        Titles.Clear();
        TargetPid = targetPid;
        EnumWindows(new EnumWindowsProc(Collect), IntPtr.Zero);
        return Handles.Count;
    }

    // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 == -4
    public static string MakeDpiAware() {
        IntPtr ctx = new IntPtr(-4);
        try {
            if (SetProcessDpiAwarenessContext(ctx)) { return "process"; }
        } catch { }
        try {
            IntPtr old = SetThreadDpiAwarenessContext(ctx);
            if (old != IntPtr.Zero) { return "thread"; }
        } catch { }
        return "none";
    }
}
"@

$dpiMode = [WinApi]::MakeDpiAware()

$count = [WinApi]::Gather([uint32]$ProcessId)
if ($count -eq 0) {
    Write-Output "NO_WINDOW"
    exit 1
}

$bestIndex = 0
$bestArea = 0
for ($i = 0; $i -lt $count; $i++) {
    $r = New-Object WinApi+RECT
    [void][WinApi]::GetWindowRect([WinApi]::Handles[$i], [ref]$r)
    $area = ($r.Right - $r.Left) * ($r.Bottom - $r.Top)
    if ($area -gt $bestArea) {
        $bestArea = $area
        $bestIndex = $i
    }
}

$hwnd = [WinApi]::Handles[$bestIndex]
$title = [WinApi]::Titles[$bestIndex]

if ($Maximize) {
    [void][WinApi]::ShowWindow($hwnd, 3)   # SW_MAXIMIZE
    Start-Sleep -Milliseconds 900
}

$rect = New-Object WinApi+RECT
[void][WinApi]::GetWindowRect($hwnd, [ref]$rect)
$w = $rect.Right - $rect.Left
$h = $rect.Bottom - $rect.Top
if ($w -le 0 -or $h -le 0) {
    Write-Output "BAD_RECT"
    exit 1
}

$bmp = New-Object System.Drawing.Bitmap($w, $h)
$gfx = [System.Drawing.Graphics]::FromImage($bmp)
$hdc = $gfx.GetHdc()
[void][WinApi]::PrintWindow($hwnd, $hdc, 2)
$gfx.ReleaseHdc($hdc)
$gfx.Dispose()
$bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()

Write-Output ("OK title='{0}' size={1}x{2} windows={3} dpi={4} -> {5}" -f $title, $w, $h, $count, $dpiMode, $Out)
