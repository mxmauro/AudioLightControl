param(
    [string] $Executable = (Join-Path $PSScriptRoot '../obj/DashboardIntegration/bin/AudioLightStreamer.exe')
)

$ErrorActionPreference = 'Stop'
Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class DashboardWindowProbe
{
    public delegate bool Callback(IntPtr hwnd, IntPtr context);
    [DllImport("user32.dll")] public static extern bool EnumWindows(Callback callback, IntPtr context);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint processId);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr hwnd, StringBuilder text, int length);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr hwnd, StringBuilder text, int length);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hwnd, uint message, IntPtr wParam, IntPtr lParam);
    public static IntPtr Find(uint processId)
    {
        IntPtr result = IntPtr.Zero;
        Callback callback = (hwnd, context) =>
        {
            uint actual;
            GetWindowThreadProcessId(hwnd, out actual);
            var text = new StringBuilder(256);
            GetClassName(hwnd, text, text.Capacity);
            if (actual == processId && text.ToString() == "AudioLightStreamerWebViewWindow")
            {
                result = hwnd;
                return false;
            }
            return true;
        };
        EnumWindows(callback, IntPtr.Zero);
        return result;
    }
    public static string Title(IntPtr hwnd)
    {
        var text = new StringBuilder(256);
        GetWindowText(hwnd, text, text.Capacity);
        return text.ToString();
    }
}
'@

$probe = Start-Process -FilePath (Resolve-Path -LiteralPath $Executable) -Environment @{ AUDIOLIGHT_WEB_WINDOW = '1' } -WindowStyle Hidden -PassThru
try {
    $window = [IntPtr]::Zero
    $ready = $false
    for ($index = 0; $index -lt 300 -and -not $ready; $index++) {
        if ($probe.HasExited) { throw "Streamer exited before the dashboard was ready: $($probe.ExitCode)" }
        if ($window -eq [IntPtr]::Zero) { $window = [DashboardWindowProbe]::Find($probe.Id) }
        if ($window -ne [IntPtr]::Zero) {
            $title = [DashboardWindowProbe]::Title($window)
            if ($title -match '^Dashboard Test State \d+: .+') { throw "Dashboard frame failed: $title" }
            $ready = $title -eq 'Audio Light Streamer - Dashboard Test Ready'
        }
        if (-not $ready) { Start-Sleep -Milliseconds 100 }
    }
    if (-not $ready) { throw "Dashboard did not become ready. Last window title: $([DashboardWindowProbe]::Title($window))" }
    [void][DashboardWindowProbe]::PostMessage($window, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
    if (-not $probe.WaitForExit(10000)) { throw 'Streamer did not exit after closing the dashboard.' }
    Write-Output 'Dashboard connected to the live Streamer engine and closed successfully'
} finally {
    if (-not $probe.HasExited) { Stop-Process -Id $probe.Id -Force }
}
