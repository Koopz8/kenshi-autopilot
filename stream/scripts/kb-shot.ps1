# kb-shot.ps1 - save a picture of the Kenshi window (even if covered) for debugging.
param([string]$Out = (Join-Path $env:TEMP 'kenshi-shot.png'), [string]$ProcessName = 'kenshi_x64')
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class KbShot {
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint f);
  [StructLayout(LayoutKind.Sequential)] public struct R { public int l, t, r, b; }
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out R r);
}
"@
$p = Get-Process $ProcessName -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
if (-not $p) { Write-Host 'no Kenshi window'; exit 1 }
$r = New-Object KbShot+R; [void][KbShot]::GetClientRect($p.MainWindowHandle, [ref]$r)
$w = [Math]::Max(1, $r.r - $r.l); $h = [Math]::Max(1, $r.b - $r.t)
$bmp = New-Object Drawing.Bitmap $w, $h
$g = [Drawing.Graphics]::FromImage($bmp); $dc = $g.GetHdc()
[void][KbShot]::PrintWindow($p.MainWindowHandle, $dc, 3); $g.ReleaseHdc($dc)
$bmp.Save($Out); Write-Host "$Out ($w x $h, '$($p.MainWindowTitle)')"
