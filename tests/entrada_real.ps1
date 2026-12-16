# Prueba con entrada sintética sobre la app real: atajo, trazo con el ratón, Esc, foco y dibujo momentáneo.
# Espera a que el usuario no toque el equipo y aborta si el lienzo no está bajo el cursor antes de pulsar.
param([string]$Exe = "$PSScriptRoot\..\build\Pizarra.exe", [int]$Reposo = 10, [string]$Captura = "")

Add-Type -ReferencedAssemblies System.Drawing @"
using System; using System.Runtime.InteropServices; using System.Text; using System.Drawing;
public static class W {
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern bool GetCursorPos(out POINT p);
  [DllImport("user32.dll")] public static extern IntPtr WindowFromPoint(POINT p);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern IntPtr GetAncestor(IntPtr h, uint f);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
  [DllImport("user32.dll")] public static extern void mouse_event(uint flags, int dx, int dy, uint data, UIntPtr extra);
  [DllImport("user32.dll")] public static extern short GetAsyncKeyState(int vk);
  [DllImport("user32.dll")] public static extern bool GetLastInputInfo(ref LASTINPUTINFO i);
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
  [StructLayout(LayoutKind.Sequential)] public struct LASTINPUTINFO { public uint cbSize, dwTime; }
  public static uint IdleMs() { var i = new LASTINPUTINFO(); i.cbSize = 8; GetLastInputInfo(ref i); return (uint)Environment.TickCount - i.dwTime; }
  public static string ClassAt(int x, int y) { var p = new POINT(); p.X = x; p.Y = y; return Cls(GetAncestor(WindowFromPoint(p), 2)); }
  public static string Cls(IntPtr h) { var s = new StringBuilder(256); GetClassName(h, s, 256); return s.ToString(); }
  public static void Key(byte vk, bool up) { keybd_event(vk, 0, up ? 2u : 0u, UIntPtr.Zero); }
  [DllImport("user32.dll")] public static extern int GetSystemMetrics(int i);
  public static void Move(int x, int y) { mouse_event(0x8001, x * 65535 / (GetSystemMetrics(0) - 1), y * 65535 / (GetSystemMetrics(1) - 1), 0, UIntPtr.Zero); }
  public static void Down() { mouse_event(2, 0, 0, 0, UIntPtr.Zero); }
  public static void Up() { mouse_event(4, 0, 0, 0, UIntPtr.Zero); }
  public static void Save(int x0, int y0, int x1, int y1, string path) {
    using (var b = new Bitmap(x1 - x0, y1 - y0)) { using (var g = Graphics.FromImage(b)) g.CopyFromScreen(x0, y0, 0, 0, b.Size); b.Save(path); }
  }
  public static int Yellow(int x0, int y0, int x1, int y1) {
    using (var b = new Bitmap(x1 - x0, y1 - y0)) {
      using (var g = Graphics.FromImage(b)) g.CopyFromScreen(x0, y0, 0, 0, b.Size);
      int n = 0;
      for (int y = 0; y < b.Height; y++) for (int x = 0; x < b.Width; x++) { var c = b.GetPixel(x, y); if (c.R > 220 && c.G > 180 && c.B < 80) n++; }
      return n;
    }
  }
}
"@
[W]::SetProcessDPIAware() | Out-Null
$ok = 0; $mal = 0
function Comprueba($cond, $texto) { if ($cond) { $script:ok++; "[OK] $texto" } else { $script:mal++; "[FALLO] $texto" } }
function Suelta() { [W]::Up(); foreach ($k in 0x44, 0x12, 0x11) { [W]::Key($k, $true) } }

$t0 = Get-Date
while ([W]::IdleMs() -lt $Reposo * 1000) { if (((Get-Date) - $t0).TotalMinutes -gt 5) { "Sin reposo del usuario en 5 min: no se prueba"; exit 2 }; Start-Sleep -Milliseconds 500 }

$fg = [W]::GetForegroundWindow()
$antes = New-Object W+POINT; [W]::GetCursorPos([ref]$antes) | Out-Null
Get-Process Pizarra -ErrorAction SilentlyContinue | Stop-Process
$app = Start-Process $Exe -PassThru
Start-Sleep -Milliseconds 1500
$cx = 960; $cy = 560; $y2 = $cy + 150
$base1 = [W]::Yellow(740, $cy - 50, 1180, $cy + 50); $base2 = [W]::Yellow(740, $y2 - 30, 1140, $y2 + 30)
try {
  # 1. Pulsación corta: alterna al modo dibujo.
  [W]::SetCursorPos($cx, $cy) | Out-Null
  [W]::Key(0x11, $false); [W]::Key(0x12, $false); [W]::Key(0x44, $false); [W]::Key(0x44, $true); [W]::Key(0x12, $true); [W]::Key(0x11, $true)
  Start-Sleep -Milliseconds 500
  $bajo = [W]::ClassAt($cx, $cy)
  Comprueba ($bajo -eq "PizarraLienzo") "Ctrl+Alt+D activa el lienzo bajo el cursor ($bajo)"
  if ($bajo -ne "PizarraLienzo") { throw "El lienzo no está bajo el cursor: no se pulsa" }
  Comprueba ([W]::Cls([W]::GetForegroundWindow()) -eq "PizarraLienzo") "El lienzo recibe el teclado"
  [W]::SetCursorPos(760, $cy) | Out-Null; Start-Sleep -Milliseconds 50
  if ([W]::ClassAt(760, $cy) -ne "PizarraLienzo") { throw "abortado antes del clic" }
  [W]::Down()
  for ($i = 1; $i -le 40; $i++) { [W]::Move(760 + $i * 10, $cy + [int](30 * [Math]::Sin($i / 6.0))) ; Start-Sleep -Milliseconds 8 }
  [W]::Up()
  Start-Sleep -Milliseconds 400
  $n = [W]::Yellow(740, $cy - 50, 1180, $cy + 50) - $base1
  Comprueba ($n -gt 1500) "El trazo con el ratón se ve ($n píxeles amarillos)"
  if ($Captura) { [W]::Save(700, $cy - 80, 1220, $cy + 80, $Captura) }
  # 2. Esc vuelve al ratón y devuelve el foco.
  [W]::Key(0x1B, $false); [W]::Key(0x1B, $true)
  Start-Sleep -Milliseconds 400
  Comprueba ([W]::ClassAt($cx, $cy) -ne "PizarraLienzo") "Esc vuelve al modo ratón: los clics atraviesan"
  Comprueba ([W]::GetForegroundWindow() -eq $fg) "El foco vuelve a la ventana anterior"
  Comprueba ([W]::Yellow(740, $cy - 50, 1180, $cy + 50) - $base1 -gt 1500) "En modo ratón el trazo sigue visible"
  # 3. Mantener el atajo: dibujo momentáneo.
  [W]::SetCursorPos(760, $y2) | Out-Null
  [W]::Key(0x11, $false); [W]::Key(0x12, $false); [W]::Key(0x44, $false)
  Start-Sleep -Milliseconds 500
  if ([W]::ClassAt(760, $y2) -ne "PizarraLienzo") { throw "Momentáneo: el lienzo no está bajo el cursor" }
  [W]::Down()
  for ($i = 1; $i -le 30; $i++) { [W]::Move(760 + $i * 12, $y2) ; Start-Sleep -Milliseconds 8 }
  [W]::Up()
  [W]::Key(0x44, $true); [W]::Key(0x12, $true); [W]::Key(0x11, $true)
  Start-Sleep -Milliseconds 400
  Comprueba ([W]::ClassAt($cx, $y2) -ne "PizarraLienzo") "Al soltar el atajo mantenido vuelve al ratón"
  Comprueba ([W]::Yellow(740, $y2 - 30, 1140, $y2 + 30) - $base2 -gt 1000) "El trazo momentáneo se queda"
  # 4. Borrar todo con Ctrl+Alt+B.
  [W]::Key(0x11, $false); [W]::Key(0x12, $false); [W]::Key(0x42, $false); [W]::Key(0x42, $true); [W]::Key(0x12, $true); [W]::Key(0x11, $true)
  Start-Sleep -Milliseconds 400
  Comprueba ([W]::Yellow(740, $cy - 50, 1180, $cy + 50) - $base1 -lt 50 -and [W]::Yellow(740, $y2 - 30, 1140, $y2 + 30) - $base2 -lt 50) "Ctrl+Alt+B borra todo"
  Start-Sleep -Seconds 2
  $app.Refresh(); $mb = $app.PrivateMemorySize64 / 1MB; $cpu0 = $app.TotalProcessorTime.TotalMilliseconds
  Start-Sleep -Seconds 3
  $app.Refresh(); $cpu = $app.TotalProcessorTime.TotalMilliseconds - $cpu0
  Comprueba ($mb -lt 60) ("Memoria privada en reposo tras usarla: {0:N1} MB" -f $mb)
  Comprueba ($cpu -lt 30) ("CPU en reposo: {0:N0} ms en 3 s" -f $cpu)
} catch { $mal++; "[ABORTADO] $_" }
finally {
  Suelta
  [W]::SetCursorPos($antes.X, $antes.Y) | Out-Null
  if ($app -and !$app.HasExited) { Stop-Process -Id $app.Id }
}
"$ok correctas, $mal fallos"
if ($mal) { exit 1 }
