# Drives the visible Creator window with window messages (the mouse cursor is not moved) and captures its
# windows as PNG files in build\visible. For what hidden runs cannot reach: the Windows file dialog and the
# close question. creator.exe must be running with a window (no CREATOR_HIDDEN).
# Commands, separated by ';' (positions are ST screen positions, 640x400):
#   shot name | windows | click x y | move x y | press x y | release x y | key vk(hex) | wait ms | log name
#   file path    (types the path into the open/save dialog and presses its default button)
#   button text  (presses a button of a dialog or message box, e.g. Yes, No, Cancel)
#   close        (asks the window to close, like the X button)
# Usage: window-drive.ps1 -Commands "move 87 9;wait 800;click 124 27;wait 2500;file C:\x\TAKE.SON;wait 4000;shot loaded"
param([string]$Commands)
Add-Type -ReferencedAssemblies System.Drawing @'
using System; using System.Text; using System.Runtime.InteropServices; using System.Collections.Generic;
public static class W {
    public delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc p, IntPtr l);
    [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr parent, EnumProc p, IntPtr l);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll", CharSet = CharSet.Auto)] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll", CharSet = CharSet.Auto)] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll", CharSet = CharSet.Auto)] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, string l);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
    [DllImport("user32.dll")] public static extern int GetDlgCtrlID(IntPtr h);
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    public static List<IntPtr> Top(uint pid) {
        var list = new List<IntPtr>();
        EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p); if (p == pid && IsWindowVisible(h)) list.Add(h); return true; }, IntPtr.Zero);
        return list;
    }
    public static List<IntPtr> Children(IntPtr parent) {
        var list = new List<IntPtr>();
        EnumChildWindows(parent, (h, l) => { list.Add(h); return true; }, IntPtr.Zero);
        return list;
    }
    public static string Text(IntPtr h) { var s = new StringBuilder(256); GetWindowText(h, s, 256); return s.ToString(); }
    public static string Class(IntPtr h) { var s = new StringBuilder(256); GetClassName(h, s, 256); return s.ToString(); }
    public static void Shot(IntPtr h, string file) {
        RECT r; GetWindowRect(h, out r);
        using (var b = new System.Drawing.Bitmap(Math.Max(1, r.R - r.L), Math.Max(1, r.B - r.T))) {
            using (var g = System.Drawing.Graphics.FromImage(b)) { IntPtr dc = g.GetHdc(); PrintWindow(h, dc, 2); g.ReleaseHdc(dc); }
            b.Save(file, System.Drawing.Imaging.ImageFormat.Png);
        }
    }
}
'@
$out = Join-Path $PSScriptRoot 'build\visible'
$proc = Get-Process creator -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $proc) { 'creator is not running'; return }
function Main { [W]::Top($proc.Id) | Where-Object { [W]::Class($_) -eq 'CreatorScreen' } | Select-Object -First 1 }
function Dialog { [W]::Top($proc.Id) | Where-Object { [W]::Class($_) -eq '#32770' } | Select-Object -First 1 }
function Point([double]$x, [double]$y) {                       # ST screen position -> client position of the main window
    $r = New-Object W+RECT; [void][W]::GetClientRect((Main), [ref]$r)
    $scale = [Math]::Min($r.R / 640.0, $r.B / 400.0)
    $cx = [int](($r.R - 640 * $scale) / 2 + ($x + 0.5) * $scale); $cy = [int](($r.B - 400 * $scale) / 2 + ($y + 0.5) * $scale)
    [IntPtr]($cy * 65536 + $cx)
}
foreach ($command in ($Commands -split ';')) {
    $a = $command.Trim() -split '\s+', 2
    $rest = if ($a.Count -gt 1) { $a[1] } else { '' }
    switch ($a[0]) {
        'wait'    { Start-Sleep -Milliseconds ([int]$rest) }
        'shot'    { $i = 0; foreach ($h in [W]::Top($proc.Id)) { $f = "$out\$rest-$i.png"; [W]::Shot($h, $f); "shot $f  [$([W]::Class($h))] $([W]::Text($h))"; $i++ } }
        'windows' { foreach ($h in [W]::Top($proc.Id)) { $r = New-Object W+RECT; [void][W]::GetClientRect($h, [ref]$r); "window [$([W]::Class($h))] '$([W]::Text($h))' client $($r.R)x$($r.B)"
                        if ([W]::Class($h) -eq '#32770') { foreach ($c in [W]::Children($h)) { $t = [W]::Text($c); if ($t -or [W]::Class($c) -eq 'Edit') { "    child [$([W]::Class($c))] id $([W]::GetDlgCtrlID($c)) '$t'" } } } } }
        'move'    { $p = $rest -split '\s+'; [void][W]::PostMessage((Main), 0x200, [IntPtr]0, (Point $p[0] $p[1])) }
        'press'   { $p = $rest -split '\s+'; $l = Point $p[0] $p[1]; [void][W]::PostMessage((Main), 0x200, [IntPtr]0, $l); [void][W]::PostMessage((Main), 0x201, [IntPtr]1, $l) }
        'release' { $p = $rest -split '\s+'; [void][W]::PostMessage((Main), 0x202, [IntPtr]0, (Point $p[0] $p[1])) }
        'click'   { $p = $rest -split '\s+'; $l = Point $p[0] $p[1]; [void][W]::PostMessage((Main), 0x200, [IntPtr]0, $l); Start-Sleep -Milliseconds 80
                    [void][W]::PostMessage((Main), 0x201, [IntPtr]1, $l); Start-Sleep -Milliseconds 120; [void][W]::PostMessage((Main), 0x202, [IntPtr]0, $l) }
        'key'     { $vk = [Convert]::ToInt32($rest, 16); [void][W]::PostMessage((Main), 0x100, [IntPtr]$vk, [IntPtr]1); Start-Sleep -Milliseconds 60; [void][W]::PostMessage((Main), 0x101, [IntPtr]$vk, [IntPtr]1) }
        'file'    { $d = Dialog; if (-not $d) { 'no dialog'; break }
                    $edit = [W]::Children($d) | Where-Object { [W]::Class($_) -eq 'Edit' } | Select-Object -First 1
                    [void][W]::SendMessage($edit, 0x0C, [IntPtr]0, $rest); Start-Sleep -Milliseconds 200
                    [void][W]::PostMessage($d, 0x111, [IntPtr]1, [IntPtr]0); "file dialog '$([W]::Text($d))' answered with $rest" }
        'button'  { $d = Dialog; if (-not $d) { 'no dialog'; break }
                    $b = [W]::Children($d) | Where-Object { [W]::Class($_) -eq 'Button' -and ([W]::Text($_) -replace '&', '') -eq $rest } | Select-Object -First 1
                    if ($b) { [void][W]::PostMessage($d, 0x111, [IntPtr]([W]::GetDlgCtrlID($b)), $b); "pressed '$rest' in '$([W]::Text($d))'" } else { "no button '$rest'" } }
        'log'     { "log $rest $(@(Get-Content (Join-Path $out 'midi.log') -ErrorAction SilentlyContinue).Count)" }
        'close'   { [void][W]::PostMessage((Main), 0x10, [IntPtr]0, [IntPtr]0) }
    }
}
$proc.Refresh(); 'running: ' + (-not $proc.HasExited)
