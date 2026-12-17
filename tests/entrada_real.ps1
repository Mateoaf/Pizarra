# Prueba con entrada sintética sobre la app real: atajo, trazo con el ratón, Esc, foco, dibujo momentáneo,
# menú radial, Mayús, forma inteligente, texto, borrador, foco en modo ratón y copiar; de la fase 3, zoom con la
# rueda, congelar, páginas de la pizarra y escribir en las notas; láser en modo ratón; zoom en vivo.
# Espera a que el usuario no toque el equipo y aborta si el lienzo no está bajo el cursor antes de pulsar.
# Guarda y repone los ajustes, las notas y el texto del portapapeles del usuario.
param([string]$Exe = "$PSScriptRoot\..\build\Pizarra.exe", [int]$Reposo = 10, [string]$Captura = "")

Add-Type -ReferencedAssemblies System.Drawing, System.Windows.Forms @"
using System; using System.Runtime.InteropServices; using System.Text; using System.Drawing; using System.Threading;
using System.Windows.Forms;
// Fondo gris conocido que no se activa ni sale en la barra de tareas; cuenta los clics que le llegan.
public class Fondo : Form {
  public static int Clics;
  public Fondo(int x, int y, int w, int h) {
    FormBorderStyle = FormBorderStyle.None; StartPosition = FormStartPosition.Manual; Bounds = new Rectangle(x, y, w, h);
    BackColor = Color.FromArgb(200, 200, 200); ShowInTaskbar = false; TopMost = true;
    MouseDown += (s, e) => Clics++;
  }
  protected override bool ShowWithoutActivation { get { return true; } }
  protected override CreateParams CreateParams { get { var p = base.CreateParams; p.ExStyle |= 0x08000000 | 0x80 | 0x8; return p; } }
  public static Fondo Abre(int x, int y, int w, int h) {
    Fondo f = null; var listo = new ManualResetEvent(false);
    var t = new Thread(() => { f = new Fondo(x, y, w, h); f.Shown += (s, e) => listo.Set(); Application.Run(f); });
    t.SetApartmentState(ApartmentState.STA); t.IsBackground = true; t.Start(); listo.WaitOne(5000); return f;
  }
  public void Cierra() { BeginInvoke(new Action(() => Close())); }
}
public static class W {
  [DllImport("user32.dll")] public static extern uint GetDpiForSystem();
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
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string cls, string title);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  public static void Wheel(int d) { mouse_event(0x0800, 0, 0, (uint)d, UIntPtr.Zero); }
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
  public static void RDown() { mouse_event(8, 0, 0, 0, UIntPtr.Zero); }
  public static void RUp() { mouse_event(0x10, 0, 0, 0, UIntPtr.Zero); }
  public static int Lum(int x, int y) {
    using (var b = new Bitmap(1, 1)) { using (var g = Graphics.FromImage(b)) g.CopyFromScreen(x, y, 0, 0, b.Size); return b.GetPixel(0, 0).G; }
  }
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
  // Ampliación de la lupa de Windows (el zoom en vivo): GDI no la ve, así que se pregunta a la lupa.
  [DllImport("Magnification.dll")] static extern bool MagInitialize();
  [DllImport("Magnification.dll")] static extern bool MagGetFullscreenTransform(out float z, out int x, out int y);
  static bool magInit;
  public static float Lupa() {
    if (!magInit) magInit = MagInitialize();
    float z; int x, y;
    return MagGetFullscreenTransform(out z, out x, out y) ? z : -1;
  }
}
"@
[W]::SetProcessDPIAware() | Out-Null
$ok = 0; $mal = 0
function Comprueba($cond, $texto) { if ($cond) { $script:ok++; "[OK] $texto" } else { $script:mal++; "[FALLO] $texto" } }
function Suelta() { [W]::Up(); [W]::RUp(); foreach ($k in 0x44, 0x46, 0x12, 0x11, 0x10) { [W]::Key($k, $true) } }
function Pulsa([byte[]]$teclas) { foreach ($k in $teclas) { [W]::Key($k, $false) }; [array]::Reverse($teclas); foreach ($k in $teclas) { [W]::Key($k, $true) }; Start-Sleep -Milliseconds 120 }
function Memoria($tras) { $app.Refresh(); "  memoria tras {0}: {1:N1} MB" -f $tras, ($app.PrivateMemorySize64 / 1MB) }
function Lienzo($x, $y) { if ([W]::ClassAt($x, $y) -ne "PizarraLienzo") { throw "El lienzo no está bajo el cursor en $x,$y`: no se pulsa" } }
function Arrastra($puntos, [int]$quieto = 0) {
  [W]::SetCursorPos($puntos[0][0], $puntos[0][1]) | Out-Null; Start-Sleep -Milliseconds 60
  Lienzo $puntos[0][0] $puntos[0][1]
  [W]::Down()
  foreach ($p in $puntos) { [W]::Move($p[0], $p[1]); Start-Sleep -Milliseconds 8 }
  if ($quieto) { Start-Sleep -Milliseconds $quieto }
  [W]::Up(); Start-Sleep -Milliseconds 300
}

$t0 = Get-Date
while ([W]::IdleMs() -lt $Reposo * 1000) { if (((Get-Date) - $t0).TotalMinutes -gt 5) { "Sin reposo del usuario en 5 min: no se prueba"; exit 2 }; Start-Sleep -Milliseconds 500 }

$ajustes = "$env:APPDATA\Pizarra\ajustes.txt"; $copiaAjustes = "$env:TEMP\pizarra_ajustes_prueba.txt"
if (Test-Path $ajustes) { Copy-Item $ajustes $copiaAjustes -Force }
$notas = "$env:APPDATA\Pizarra\notas.txt"; $copiaNotas = "$env:TEMP\pizarra_notas_prueba.txt"; $habiaNotas = Test-Path $notas
if ($habiaNotas) { Copy-Item $notas $copiaNotas -Force }
$textoUsuario = Get-Clipboard -Raw -ErrorAction SilentlyContinue
$fondo = $null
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
  Memoria "la fase 1"
  $s = [W]::GetDpiForSystem() / 96.0
  $zona = { [W]::Yellow(740, $cy - 110, 1180, $cy + 110) - $base0 }
  $base0 = [W]::Yellow(740, $cy - 110, 1180, $cy + 110)
  # 5. Menú radial con un solo gesto: botón derecho, arrastrar hasta el amarillo y soltar.
  [W]::SetCursorPos($cx, $cy) | Out-Null
  Pulsa 0x11, 0x12, 0x44
  Start-Sleep -Milliseconds 400
  Lienzo $cx $cy
  Pulsa 0x31  # 1: lápiz
  [W]::RDown(); Start-Sleep -Milliseconds 250
  Comprueba ([W]::ClassAt($cx, $cy) -eq "PizarraPanel") "El botón derecho abre el menú radial"
  $amarillo = [int]($cy - 55 * $s)
  for ($i = 1; $i -le 10; $i++) { [W]::Move($cx, [int]($cy + ($amarillo - $cy) * $i / 10)); Start-Sleep -Milliseconds 15 }
  [W]::RUp(); Start-Sleep -Milliseconds 250
  Comprueba ([W]::ClassAt($cx, $amarillo) -eq "PizarraLienzo") "Al soltar sobre un color, el menú radial se cierra"
  # 6. Mayús: la línea a mano sale recta.
  [W]::Key(0x10, $false)
  $pts = @(); for ($i = 0; $i -le 34; $i++) { $pts += ,@((760 + $i * 10), [int]($cy + $i * 0.65 + 4 * [Math]::Sin($i / 2.0))) }
  Arrastra $pts
  [W]::Key(0x10, $true)
  $fin = [W]::Yellow(1085, $cy - 6, 1100, $cy + 6); $abajo = [W]::Yellow(1085, $cy + 15, 1100, $cy + 30)
  Comprueba ($fin -gt 20 -and $abajo -lt 10) "Con Mayús el trazo queda recto y horizontal (fin $fin, abajo $abajo)"
  Comprueba ($fin -gt 20) "El color elegido en el menú radial es el amarillo"
  Pulsa 0x11, 0x5A  # Ctrl+Z
  Memoria "el menú radial y Mayús"
  # 7. Forma inteligente: un rectángulo a mano que se deja quieto medio segundo.
  $pts = @()
  for ($i = 0; $i -le 34; $i++) { $pts += ,@((760 + $i * 10), [int]($cy - 80 + 3 * [Math]::Sin($i))) }
  for ($i = 0; $i -le 16; $i++) { $pts += ,@([int](1100 + 3 * [Math]::Sin($i)), ($cy - 80 + $i * 10)) }
  for ($i = 0; $i -le 34; $i++) { $pts += ,@((1100 - $i * 10), [int]($cy + 80 + 3 * [Math]::Sin($i))) }
  for ($i = 0; $i -le 16; $i++) { $pts += ,@([int](760 + 3 * [Math]::Sin($i)), ($cy + 80 - $i * 10)) }
  Arrastra $pts 800
  $n1 = & $zona
  Pulsa 0x11, 0x5A
  $n2 = & $zona
  Pulsa 0x11, 0x5A
  $n3 = & $zona
  Comprueba ($n1 -gt 1000 -and $n2 -gt 1000 -and $n3 -lt 50) "Forma inteligente: Ctrl+Z devuelve el trazo a mano y otro Ctrl+Z lo quita ($n1, $n2, $n3)"
  # 8. Texto: las letras escriben (la L no cambia al láser).
  Pulsa 0x58  # X: texto
  Arrastra @(,@(800, $cy))
  foreach ($k in 0x48, 0x4F, 0x4C, 0x41) { Pulsa $k }
  Start-Sleep -Milliseconds 200
  $nt = & $zona
  Pulsa 0x1B  # Esc: termina el texto, sigue en modo dibujo
  Start-Sleep -Milliseconds 200
  Comprueba ($nt -gt 150 -and (& $zona) -gt 150 -and [W]::ClassAt($cx, $cy) -eq "PizarraLienzo") "Escribir texto ($nt píxeles); Esc lo termina sin salir del modo dibujo"
  Memoria "el texto"
  # 9. Borrador.
  Pulsa 0x45  # E
  $pts = @(); for ($i = 0; $i -le 30; $i++) { $pts += ,@((780 + $i * 8), $cy) }
  Arrastra $pts
  $nb = & $zona
  Pulsa 0x11, 0x5A
  Comprueba ($nb -lt 30 -and (& $zona) -gt 150) "El borrador quita el texto y Ctrl+Z lo devuelve ($nb)"
  Pulsa 0x11, 0x12, 0x42
  Pulsa 0x31
  Pulsa 0x1B  # al ratón
  Start-Sleep -Milliseconds 300
  # 10. Foco en modo ratón: sigue al cursor y los clics llegan a la ventana de debajo.
  $fondo = [Fondo]::Abre($cx - 500, $cy - 250, 1000, 500)
  Start-Sleep -Milliseconds 500
  $ax = $cx - 300; $bx = $cx + 300
  [W]::SetCursorPos($ax - 20, $cy) | Out-Null; [W]::Move($ax, $cy); Start-Sleep -Milliseconds 100
  $l0 = [W]::Lum($bx, $cy)
  Pulsa 0x11, 0x12, 0x46
  Start-Sleep -Milliseconds 400
  $la = [W]::Lum($ax, $cy); $lb = [W]::Lum($bx, $cy)
  Comprueba ($l0 -gt 180 -and $la -gt 180 -and $lb -lt 110) "Ctrl+Alt+F: el foco oscurece fuera y no en el cursor (dentro $la, fuera $lb)"
  $clase = [W]::ClassAt($ax, $cy)
  Comprueba ($clase -like "WindowsForms*") "Con el foco, debajo del cursor está la ventana de debajo ($clase)"
  if ($clase -like "WindowsForms*") { $c0 = [Fondo]::Clics; [W]::Down(); [W]::Up(); Start-Sleep -Milliseconds 200
    Comprueba ([Fondo]::Clics -eq $c0 + 1) "Con el foco, el clic llega a la ventana de debajo" }
  for ($i = 1; $i -le 20; $i++) { [W]::Move([int]($ax + ($bx - $ax) * $i / 20), $cy); Start-Sleep -Milliseconds 10 }
  Start-Sleep -Milliseconds 300
  $la = [W]::Lum($ax, $cy); $lb = [W]::Lum($bx, $cy)
  Comprueba ($lb -gt 180 -and $la -lt 110) "El foco sigue al cursor en modo ratón (nuevo $lb, antiguo $la)"
  Pulsa 0x11, 0x12, 0x46
  Start-Sleep -Milliseconds 300
  Comprueba ([W]::Lum($ax, $cy) -gt 180) "Ctrl+Alt+F otra vez quita el foco"
  $fondo.Cierra(); $fondo = $null
  Memoria "el foco"
  # 11. Copiar el monitor.
  [W]::SetCursorPos($cx, $cy) | Out-Null
  Pulsa 0x11, 0x12, 0x44
  Start-Sleep -Milliseconds 400
  $pts = @(); for ($i = 0; $i -le 30; $i++) { $pts += ,@((780 + $i * 10), $cy) }
  Arrastra $pts
  Pulsa 0x11, 0x43  # Ctrl+C
  Start-Sleep -Milliseconds 400
  # Se lee el PNG (lo que usan Discord y los navegadores); el mapa de bits lo haría la app solo si alguien lo pide.
  $png = [System.Windows.Forms.Clipboard]::GetData("PNG")
  $img = if ($png) { [System.Drawing.Image]::FromStream($png) } else { $null }
  Comprueba ($img -and $img.Width -ge 1000) ("Ctrl+C deja la pantalla en el portapapeles como PNG ({0}x{1})" -f $img.Width, $img.Height)
  Comprueba ([System.Windows.Forms.Clipboard]::ContainsImage()) "También se ofrece como mapa de bits"
  if ($img) { $img.Dispose() }
  Pulsa 0x11, 0x12, 0x42
  Pulsa 0x1B
  Memoria "copiar"
  # 16. Láser en modo ratón: Ctrl+Alt+L, la estela sigue al cursor y el clic llega a la ventana de debajo.
  $fondo = [Fondo]::Abre($cx - 500, $cy - 250, 1000, 500)
  Start-Sleep -Milliseconds 500
  [W]::SetCursorPos($cx - 300, $cy) | Out-Null
  Pulsa 0x11, 0x12, 0x4C
  Start-Sleep -Milliseconds 200
  for ($i = 1; $i -le 30; $i++) { [W]::Move($cx - 300 + $i * 15, $cy); Start-Sleep -Milliseconds 10 }
  $nl = [W]::Yellow($cx - 320, $cy - 20, $cx + 170, $cy + 20)
  $clase = [W]::ClassAt($cx + 150, $cy)
  Comprueba ($nl -gt 100) "Ctrl+Alt+L: la estela del láser sigue al ratón ($nl píxeles)"
  Comprueba ($clase -like "WindowsForms*") "Con el láser, debajo del cursor está la ventana de debajo ($clase)"
  if ($clase -like "WindowsForms*") { $c0 = [Fondo]::Clics; [W]::Down(); [W]::Up(); Start-Sleep -Milliseconds 200
    Comprueba ([Fondo]::Clics -eq $c0 + 1) "Con el láser, el clic llega a la ventana de debajo" }
  Pulsa 0x11, 0x12, 0x4C
  Start-Sleep -Milliseconds 300
  Comprueba ([W]::Yellow($cx - 320, $cy - 20, $cx + 170, $cy + 20) -lt 30) "Ctrl+Alt+L otra vez quita el láser"
  $fondo.Cierra(); $fondo = $null
  Memoria "el láser"
  # 17. Una ventana «siempre encima» de otro programa que aparece después no tapa lo dibujado (ni la censura).
  Pulsa 0x11, 0x12, 0x44
  Start-Sleep -Milliseconds 300
  $pts = @(); for ($i = 0; $i -le 30; $i++) { $pts += ,@(($cx - 150 + $i * 10), ($cy + 60)) }
  Arrastra $pts
  Pulsa 0x1B
  Start-Sleep -Milliseconds 300
  $y0 = [W]::Yellow($cx - 160, $cy + 40, $cx + 160, $cy + 80)
  $fondo = [Fondo]::Abre($cx - 300, $cy - 100, 600, 300)
  Start-Sleep -Milliseconds 600
  $y1 = [W]::Yellow($cx - 160, $cy + 40, $cx + 160, $cy + 80)
  Comprueba ($y0 -gt 300 -and $y1 -gt $y0 * 0.8) "Una ventana «siempre encima» que aparece luego queda debajo del trazo ($y0 -> $y1 píxeles)"
  $fondo.Cierra(); $fondo = $null
  Pulsa 0x11, 0x12, 0x42
  Start-Sleep -Milliseconds 300
  # 12. Zoom en vivo: Ctrl+Alt+Z amplía la pantalla con la lupa de Windows, la rueda amplía más y Esc la devuelve
  # a 1x. Después, el zoom congelado (P y Ctrl+Alt+Z): amplía lo que hay (también un trazo) y se dibuja en él.
  $fondo = [Fondo]::Abre(0, 0, [W]::GetSystemMetrics(0), [W]::GetSystemMetrics(1))
  Start-Sleep -Milliseconds 500
  [W]::SetCursorPos($cx, $cy) | Out-Null
  Pulsa 0x11, 0x12, 0x44
  Start-Sleep -Milliseconds 400
  $pts = @(); for ($i = 0; $i -le 10; $i++) { $pts += ,@(($cx - 50 + $i * 10), ($cy - 60)) }
  Arrastra $pts
  Pulsa 0x1B
  Start-Sleep -Milliseconds 300
  $caja = { [W]::Yellow($cx - 260, $cy - 220, $cx + 260, $cy + 60) }
  $z1 = & $caja
  [W]::SetCursorPos($cx, $cy) | Out-Null
  Pulsa 0x11, 0x12, 0x5A
  Start-Sleep -Milliseconds 500
  $l1 = [W]::Lupa()
  Comprueba ([Math]::Abs($l1 - 2) -lt 0.01) "Ctrl+Alt+Z: zoom en vivo a 2x ($l1)"
  Comprueba ([W]::ClassAt($cx, $cy) -eq "PizarraLienzo") "En el zoom en vivo el lienzo recibe el ratón (para seguirlo)"
  [W]::Wheel(120); Start-Sleep -Milliseconds 200
  $l2 = [W]::Lupa()
  [W]::Wheel(-120); Start-Sleep -Milliseconds 200
  $l3 = [W]::Lupa()
  Comprueba ([Math]::Abs($l2 - 2.5) -lt 0.01 -and [Math]::Abs($l3 - 2) -lt 0.01) "La rueda amplía y desamplía la pantalla en vivo ($l3 -> $l2)"
  $pts = @(); for ($i = 0; $i -le 10; $i++) { $pts += ,@(($cx - 50 + $i * 10), ($cy + 100)) }
  Arrastra $pts
  Start-Sleep -Milliseconds 200
  $l5 = [W]::Lupa()
  $yz = [W]::Yellow($cx - 120, $cy + 60, $cx + 120, $cy + 140)
  Comprueba ([Math]::Abs($l5 - 1) -lt 0.01 -and $yz -gt 200) "Arrastrar en el zoom en vivo lo congela y dibuja encima (lupa $l5, $yz píxeles)"
  Pulsa 0x1B
  Start-Sleep -Milliseconds 400
  $l4 = [W]::Lupa()
  Comprueba ([Math]::Abs($l4 - 1) -lt 0.01 -and [W]::ClassAt($cx, $cy) -ne "PizarraLienzo") "Esc suelta el zoom, la pantalla queda a 1x y vuelve al ratón ($l4)"
  Memoria "el zoom en vivo"
  Pulsa 0x11, 0x12, 0x44
  Start-Sleep -Milliseconds 300
  Pulsa 0x50
  Start-Sleep -Milliseconds 300
  [W]::SetCursorPos($cx, $cy) | Out-Null
  Pulsa 0x11, 0x12, 0x5A
  Start-Sleep -Milliseconds 500
  $z2 = & $caja
  Comprueba ($z2 -gt $z1 * 3) "P y Ctrl+Alt+Z: el trazo se ve ampliado alrededor del cursor ($z1 -> $z2 píxeles)"
  Comprueba ([W]::ClassAt($cx, $cy) -eq "PizarraLienzo") "En el zoom se puede dibujar (el lienzo recibe el ratón)"
  [W]::Wheel(120); Start-Sleep -Milliseconds 300
  $z3 = [W]::Yellow($cx - 400, $cy - 400, $cx + 400, $cy + 100)
  [W]::Wheel(-120); Start-Sleep -Milliseconds 300
  $z4 = [W]::Yellow($cx - 400, $cy - 400, $cx + 400, $cy + 100)
  Comprueba ($z3 -gt $z4 * 1.3) "La rueda amplía y desamplía ($z4 -> $z3 píxeles)"
  [W]::Key(0x11, $false); [W]::Wheel(120); [W]::Key(0x11, $true); Start-Sleep -Milliseconds 300
  $z5 = [W]::Yellow($cx - 400, $cy - 400, $cx + 400, $cy + 100)
  Comprueba ([Math]::Abs($z5 - $z4) -lt $z4 * 0.15) "Ctrl+rueda en el zoom no cambia la ampliación ($z4 -> $z5)"
  [W]::Key(0x11, $false); [W]::Wheel(-120); [W]::Key(0x11, $true)
  $pts = @(); for ($i = 0; $i -le 20; $i++) { $pts += ,@(($cx - 100 + $i * 10), ($cy + 150)) }
  Arrastra $pts
  $zd = [W]::Yellow($cx - 120, $cy + 130, $cx + 120, $cy + 170)
  Memoria "abrir el zoom"
  Pulsa 0x1B
  Start-Sleep -Milliseconds 500
  Pulsa 0x1B  # el zoom se abrió desde el modo dibujo: un Esc más para volver al ratón
  Start-Sleep -Milliseconds 300
  Comprueba ($zd -gt 500 -and [W]::Yellow($cx - 120, $cy + 130, $cx + 120, $cy + 170) -lt 30 -and [Math]::Abs((& $caja) - $z1) -lt $z1 * 0.2) "Esc sale del zoom: lo dibujado en él se va y el trazo vuelve a su tamaño"
  Comprueba ([W]::ClassAt($cx, $cy) -ne "PizarraLienzo") "Y otro Esc vuelve al ratón"
  Memoria "salir del zoom"
  # 13. Congelar con P: lo de debajo puede cambiar sin que se vea.
  Pulsa 0x11, 0x12, 0x44
  Start-Sleep -Milliseconds 300
  Pulsa 0x50
  Start-Sleep -Milliseconds 300
  $fondo.Cierra(); $fondo = $null
  Start-Sleep -Milliseconds 400
  Comprueba ([W]::Lum($cx + 300, $cy + 250) -ge 190 -and [W]::Lum($cx + 300, $cy + 250) -le 210) ("Con la pantalla congelada se sigue viendo el fondo gris aunque ya no esté (luz {0})" -f [W]::Lum($cx + 300, $cy + 250))
  Pulsa 0x50
  Start-Sleep -Milliseconds 300
  Pulsa 0x11, 0x12, 0x42
  Pulsa 0x1B
  Start-Sleep -Milliseconds 300
  # 14. Pizarra: Ctrl+Alt+K, dibujar, AvPág a una página nueva, RePág de vuelta, Esc.
  [W]::SetCursorPos($cx, $cy) | Out-Null
  Pulsa 0x11, 0x12, 0x4B
  Start-Sleep -Milliseconds 400
  $lp = [W]::Lum($cx + 300, $cy + 250)
  Comprueba ($lp -lt 60 -and [W]::ClassAt($cx, $cy) -eq "PizarraLienzo") "Ctrl+Alt+K abre la pizarra oscura para dibujar (luz $lp)"
  $pts = @(); for ($i = 0; $i -le 30; $i++) { $pts += ,@(($cx - 150 + $i * 10), $cy) }
  Arrastra $pts
  $caja2 = { [W]::Yellow($cx - 170, $cy - 20, $cx + 170, $cy + 20) }
  $p1 = & $caja2
  Pulsa 0x22  # AvPág
  Start-Sleep -Milliseconds 300
  $p2 = & $caja2
  Pulsa 0x21  # RePág
  Start-Sleep -Milliseconds 300
  $p3 = & $caja2
  Comprueba ($p1 -gt 1000 -and $p2 -lt 30 -and $p3 -gt 1000) "AvPág pasa a una página en blanco y RePág vuelve ($p1, $p2, $p3)"
  Pulsa 0x1B
  Start-Sleep -Milliseconds 400
  Comprueba ((& $caja2) -lt 30 -and [W]::ClassAt($cx, $cy) -ne "PizarraLienzo") "Esc cierra la pizarra y vuelve al ratón"
  Memoria "la pizarra"
  # 15. Notas privadas: Ctrl+Alt+N, escribir, Ctrl+Alt+N para leer (el foco vuelve) y se guardan.
  $fgAntes = [W]::GetForegroundWindow()
  Pulsa 0x11, 0x12, 0x4E
  Start-Sleep -Milliseconds 500
  $hn = [W]::FindWindow("PizarraNotas", [NullString]::Value)  # $null llegaría como "" (sin título)
  Comprueba ($hn -ne [IntPtr]::Zero -and [W]::GetAncestor([W]::GetForegroundWindow(), 2) -eq $hn) "Ctrl+Alt+N abre las notas con el teclado"
  if ($hn -ne [IntPtr]::Zero -and [W]::GetAncestor([W]::GetForegroundWindow(), 2) -eq $hn) {
    Pulsa 0x11, 0x41  # Ctrl+A: lo que hubiera se sustituye (las del usuario se reponen al final)
    foreach ($k in 0x50, 0x52, 0x55, 0x45, 0x42, 0x41) { Pulsa $k }
    Pulsa 0x11, 0x12, 0x4E
    Start-Sleep -Milliseconds 400
    Comprueba ([W]::GetForegroundWindow() -eq $fgAntes) "Al dejar de escribir, el foco vuelve a donde estaba"
    $leido = if (Test-Path $notas) { (Get-Content $notas -Raw -Encoding UTF8) } else { "" }
    Comprueba ($leido -ceq "prueba") "Las notas se guardan ($leido)"
    [W]::PostMessage($hn, 0x10, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null  # WM_CLOSE, como la X
    Start-Sleep -Milliseconds 300
    Comprueba (-not [W]::IsWindowVisible($hn)) "Cerrar las notas"
  }
  Memoria "las notas"
  Start-Sleep -Seconds 2
  $app.Refresh(); "  memoria en reposo con la copia aún en el portapapeles: {0:N1} MB" -f ($app.PrivateMemorySize64 / 1MB)
  # Al copiar otra cosa, Windows avisa y la app suelta la copia (el portapapeles del usuario se repone al final).
  [System.Windows.Forms.Clipboard]::SetText("prueba de Pizarra")
  Start-Sleep -Seconds 1
  $app.Refresh(); $mb = $app.PrivateMemorySize64 / 1MB; $cpu0 = $app.TotalProcessorTime.TotalMilliseconds
  Start-Sleep -Seconds 3
  $app.Refresh(); $cpu = $app.TotalProcessorTime.TotalMilliseconds - $cpu0
  Comprueba ($mb -lt 60) ("Memoria privada en reposo tras usarla (foco, láser, copiar, zoom, congelar, pizarra y notas), con el portapapeles ya en otra cosa: {0:N1} MB" -f $mb)
  Comprueba ($cpu -lt 30) ("CPU en reposo: {0:N0} ms en 3 s" -f $cpu)
  # Cerrar desde fuera (taskkill sin /F manda WM_CLOSE): como «Salir», en orden y con código 0.
  $registro = "$env:APPDATA\Pizarra\registro.txt"
  taskkill /PID $app.Id | Out-Null
  $cerrada = $app.WaitForExit(5000)
  $final = Get-Content $registro -Tail 1
  Comprueba ($cerrada -and $app.ExitCode -eq 0 -and $final -match "Pizarra termina") ("taskkill (sin /F) la cierra en orden: {0}" -f $(if ($cerrada) { "código $($app.ExitCode)" } else { "sigue viva" }))
  # Privacidad: el registro no guarda lo que se ha escrito con el teclado ni lo que se ha copiado.
  $todo = Get-Content $registro -Raw
  Comprueba (-not ($todo -cmatch "HOLA") -and -not $todo.Contains("prueba de Pizarra")) "El registro no contiene lo escrito (HOLA) ni lo copiado"
} catch { $mal++; "[ABORTADO] $_" }
finally {
  Suelta
  if ($fondo) { $fondo.Cierra() }
  [W]::SetCursorPos($antes.X, $antes.Y) | Out-Null
  if ($app -and !$app.HasExited) { Stop-Process -Id $app.Id }
  Start-Sleep -Milliseconds 300
  if (Test-Path $copiaAjustes) { Copy-Item $copiaAjustes $ajustes -Force; Remove-Item $copiaAjustes }
  if ($habiaNotas) { Copy-Item $copiaNotas $notas -Force; Remove-Item $copiaNotas } elseif (Test-Path $notas) { Remove-Item $notas }
  if ($textoUsuario) { Set-Clipboard -Value $textoUsuario } else { [System.Windows.Forms.Clipboard]::Clear() }
}
"$ok correctas, $mal fallos"
if ($mal) { exit 1 }
