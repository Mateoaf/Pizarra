# Medidas finales del punto 7 de PROMPT.md sobre la app real (el resto lo miden build.py test y entrada_real.ps1):
# tamaño del ejecutable, que no use red (ni bibliotecas ni conexiones), tiempo de arranque, una sola instancia,
# memoria al arrancar y que, si la matan en modo dibujo (taskkill /F), ningún lienzo se queda tapando los clics.
# Solo cierra las Pizarra que abre él, por su PID. Guarda y repone los ajustes y las notas del usuario.
param([string]$Exe = "$PSScriptRoot\..\build\Pizarra.exe", [int]$Arranques = 10)

Add-Type @"
using System; using System.Runtime.InteropServices; using System.Text;
public static class M {
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
  [StructLayout(LayoutKind.Sequential)] public struct LASTINPUTINFO { public uint cbSize, dwTime; }
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern bool GetCursorPos(out POINT p);
  [DllImport("user32.dll")] public static extern IntPtr WindowFromPoint(POINT p);
  [DllImport("user32.dll")] public static extern IntPtr GetAncestor(IntPtr h, uint f);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string cls, string title);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
  [DllImport("user32.dll")] public static extern int GetSystemMetrics(int i);
  [DllImport("user32.dll")] public static extern bool GetLastInputInfo(ref LASTINPUTINFO i);
  public static uint IdleMs() { var i = new LASTINPUTINFO(); i.cbSize = 8; GetLastInputInfo(ref i); return (uint)Environment.TickCount - i.dwTime; }
  public static string ClassAt(int x, int y) {
    var p = new POINT(); p.X = x; p.Y = y;
    var s = new StringBuilder(256); GetClassName(GetAncestor(WindowFromPoint(p), 2), s, 256); return s.ToString();
  }
  public static void Key(byte vk, bool up) { keybd_event(vk, 0, up ? 2u : 0u, UIntPtr.Zero); }
}
"@
[M]::SetProcessDPIAware() | Out-Null

$ok = 0; $mal = 0
$mios = @()  # PID de las Pizarra que abre este script: solo esas se cierran
function Comprueba($cond, $texto) { if ($cond) { $script:ok++; "[OK] $texto" } else { $script:mal++; "[FALLO] $texto" } }

$Exe = (Resolve-Path $Exe).Path
if (Get-Process Pizarra -ErrorAction SilentlyContinue) {
  "Hay una Pizarra abierta: ciérrala antes (este script solo cierra las que abre él)."; exit 2
}
$carpeta = "$env:APPDATA\Pizarra"
$registro = "$carpeta\registro.txt"
$ajustes = "$carpeta\ajustes.txt"; $copiaAjustes = "$env:TEMP\pizarra_ajustes_medidas.txt"
$notas = "$carpeta\notas.txt"; $copiaNotas = "$env:TEMP\pizarra_notas_medidas.txt"
$habiaAjustes = Test-Path $ajustes; $habiaNotas = Test-Path $notas
if ($habiaAjustes) { Copy-Item $ajustes $copiaAjustes -Force }
if ($habiaNotas) { Copy-Item $notas $copiaNotas -Force }

# Abre la app y espera a que esté lista (la línea «Lista en N ms» del registro, que se reescribe en cada arranque).
function Abre() {
  if (Test-Path $registro) { Remove-Item $registro -ErrorAction SilentlyContinue }
  $p = Start-Process $Exe -PassThru
  $script:mios += $p.Id
  $t0 = Get-Date
  while (((Get-Date) - $t0).TotalSeconds -lt 10) {
    $linea = Get-Content $registro -ErrorAction SilentlyContinue | Select-String "Lista en (\d+) ms" | Select-Object -First 1
    if ($linea) { return @{ Proc = $p; Ms = [int]$linea.Matches[0].Groups[1].Value } }
    Start-Sleep -Milliseconds 20
  }
  return @{ Proc = $p; Ms = -1 }
}
function Cierra($p) {
  taskkill /PID $p.Id | Out-Null
  if (-not $p.WaitForExit(5000)) { taskkill /F /PID $p.Id | Out-Null; $p.WaitForExit(3000) | Out-Null }
}

# Bibliotecas que importa un PE (también las de carga diferida).
function Importaciones($ruta) {
  $b = [IO.File]::ReadAllBytes($ruta)
  $pe = [BitConverter]::ToInt32($b, 0x3C)
  $nsec = [BitConverter]::ToUInt16($b, $pe + 6); $optSize = [BitConverter]::ToUInt16($b, $pe + 20)
  $opt = $pe + 24
  $dirs = $opt + 112  # PE32+
  $secs = $opt + $optSize
  function Desplaz($rva) {
    for ($i = 0; $i -lt $nsec; $i++) {
      $s = $secs + 40 * $i
      $va = [BitConverter]::ToUInt32($b, $s + 12); $tam = [Math]::Max([BitConverter]::ToUInt32($b, $s + 8), [BitConverter]::ToUInt32($b, $s + 16))
      if ($rva -ge $va -and $rva -lt $va + $tam) { return $rva - $va + [BitConverter]::ToUInt32($b, $s + 20) }
    }
    return -1
  }
  function Nombre($rva) { $o = Desplaz $rva; $e = $o; while ($b[$e] -ne 0) { $e++ }; [Text.Encoding]::ASCII.GetString($b, $o, $e - $o) }
  $lista = @()
  $imp = [BitConverter]::ToUInt32($b, $dirs + 8)
  if ($imp) { for ($o = Desplaz $imp; [BitConverter]::ToUInt32($b, $o + 12) -ne 0; $o += 20) { $lista += Nombre ([BitConverter]::ToUInt32($b, $o + 12)) } }
  $dif = [BitConverter]::ToUInt32($b, $dirs + 13 * 8)
  if ($dif) { for ($o = Desplaz $dif; [BitConverter]::ToUInt32($b, $o + 4) -ne 0; $o += 32) { $lista += Nombre ([BitConverter]::ToUInt32($b, $o + 4)) } }
  return $lista | ForEach-Object { $_.ToLower() } | Sort-Object -Unique
}

try {
  "Medidas de Pizarra ({0})" -f (Get-Date -Format "yyyy-MM-dd HH:mm")
  # 1. Tamaño.
  $kb = (Get-Item $Exe).Length / 1KB
  Comprueba ($kb -lt 2048) ("Ejecutable de menos de 2 MB: {0:N0} KB" -f $kb)

  # 2. Sin red: ni importa bibliotecas de red, ni nombra ninguna (para cargarla a mano), ni abre conexiones.
  $redes = "ws2_32", "wsock32", "mswsock", "winhttp", "wininet", "urlmon", "dnsapi", "iphlpapi", "webio", "httpapi",
           "netapi32", "mpr", "rasapi32"
  $dlls = Importaciones $Exe
  "  importa: " + ($dlls -join ", ")
  $deRed = $dlls | Where-Object { $d = $_ -replace "\.dll$", ""; $redes -contains $d }
  Comprueba (-not $deRed) ("No importa ninguna biblioteca de red{0}" -f $(if ($deRed) { ": $deRed" } else { "" }))
  $bytes = [IO.File]::ReadAllBytes($Exe)
  $ascii = [Text.Encoding]::ASCII.GetString($bytes).ToLower(); $utf16 = [Text.Encoding]::Unicode.GetString($bytes).ToLower()
  $nombradas = @($redes | Where-Object { $ascii.Contains("$_.dll") -or $utf16.Contains("$_.dll") })
  # Las únicas direcciones permitidas son los espacios de nombres XML del manifiesto (no son conexiones).
  $webs = @([regex]::Matches($ascii + " " + $utf16, 'https?://[a-z0-9./_-]+') | ForEach-Object { $_.Value } | Sort-Object -Unique |
            Where-Object { $_ -notmatch '^https?://(schemas\.microsoft\.com|www\.w3\.org)/' })
  Comprueba ($nombradas.Count -eq 0 -and $webs.Count -eq 0) ("Tampoco las nombra para cargarlas a mano ni lleva direcciones web{0}" -f $(if ($nombradas -or $webs) { ": $nombradas $webs" } else { "" }))

  # 3. Arranque, varias veces. El primero es justo después de compilar (disco aún en caché).
  $tiempos = @()
  for ($i = 1; $i -le $Arranques; $i++) {
    $a = Abre
    $tiempos += $a.Ms
    if ($i -eq 1) {
      Start-Sleep -Seconds 2
      $p = $a.Proc
      $tcp = @(Get-NetTCPConnection -OwningProcess $p.Id -ErrorAction SilentlyContinue)
      $udp = @(Get-NetUDPEndpoint -OwningProcess $p.Id -ErrorAction SilentlyContinue)
      Comprueba ($tcp.Count -eq 0 -and $udp.Count -eq 0) ("Sin conexiones de red abiertas: {0} TCP, {1} UDP" -f $tcp.Count, $udp.Count)
      $p.Refresh()
      Comprueba ($p.PrivateMemorySize64 / 1MB -lt 60) ("Memoria privada en reposo nada más arrancar: {0:N1} MB" -f ($p.PrivateMemorySize64 / 1MB))
      $cpu0 = $p.TotalProcessorTime.TotalMilliseconds; Start-Sleep -Seconds 3; $p.Refresh()
      Comprueba (($p.TotalProcessorTime.TotalMilliseconds - $cpu0) -lt 30) ("CPU en reposo nada más arrancar: {0:N0} ms en 3 s" -f ($p.TotalProcessorTime.TotalMilliseconds - $cpu0))
      # Una sola instancia: la segunda se cierra sola y la primera sigue.
      $segunda = Start-Process $Exe -PassThru
      $script:mios += $segunda.Id
      $salio = $segunda.WaitForExit(3000)
      if (-not $salio) { taskkill /F /PID $segunda.Id | Out-Null }
      Comprueba ($salio -and -not $p.HasExited) "Una sola instancia: la segunda se cierra y la primera sigue abierta"
    }
    Cierra $a.Proc
    Start-Sleep -Milliseconds 300
  }
  $validos = $tiempos | Where-Object { $_ -ge 0 } | Sort-Object
  "  arranques (ms): " + ($tiempos -join ", ")
  $mediana = if ($validos) { $validos[[int][Math]::Floor($validos.Count / 2)] } else { -1 }
  $peor = if ($validos) { $validos[-1] } else { -1 }
  Comprueba ($validos.Count -eq $Arranques -and $peor -lt 500) ("Arranque en menos de 0,5 s: mediana {0} ms, el peor {1} ms" -f $mediana, $peor)

  # 4. Matarla en modo dibujo: con el proceso se van sus ventanas y los clics vuelven a llegar a lo de debajo.
  $t0 = Get-Date
  while ([M]::IdleMs() -lt 5000) { if (((Get-Date) - $t0).TotalMinutes -gt 3) { throw "Sin 5 s de reposo del usuario en 3 min" }; Start-Sleep -Milliseconds 250 }
  $antes = New-Object M+POINT; [M]::GetCursorPos([ref]$antes) | Out-Null
  $cx = [int]([M]::GetSystemMetrics(0) / 2); $cy = [int]([M]::GetSystemMetrics(1) / 2)
  $a = Abre
  [M]::SetCursorPos($cx, $cy) | Out-Null
  Start-Sleep -Milliseconds 200
  foreach ($k in 0x11, 0x12, 0x44) { [M]::Key($k, $false) }
  foreach ($k in 0x44, 0x12, 0x11) { [M]::Key($k, $true) }
  Start-Sleep -Milliseconds 600
  $dibujando = [M]::ClassAt($cx, $cy)
  taskkill /F /PID $a.Proc.Id | Out-Null
  $a.Proc.WaitForExit(5000) | Out-Null
  Start-Sleep -Milliseconds 300
  $despues = [M]::ClassAt($cx, $cy)
  $queda = [M]::FindWindow("PizarraLienzo", $null)
  [M]::SetCursorPos($antes.X, $antes.Y) | Out-Null
  Comprueba ($dibujando -eq "PizarraLienzo" -and $despues -ne "PizarraLienzo" -and $queda -eq [IntPtr]::Zero) `
    ("Matada en modo dibujo (taskkill /F), no queda lienzo bloqueando los clics: antes «{0}», después «{1}»" -f $dibujando, $despues)
} catch { $mal++; "[ABORTADO] $_" }
finally {
  foreach ($id in $mios) { if (Get-Process -Id $id -ErrorAction SilentlyContinue) { taskkill /F /PID $id | Out-Null } }
  Start-Sleep -Milliseconds 300
  if ($habiaAjustes) { Copy-Item $copiaAjustes $ajustes -Force; Remove-Item $copiaAjustes } elseif (Test-Path $ajustes) { Remove-Item $ajustes }
  if ($habiaNotas) { Copy-Item $copiaNotas $notas -Force; Remove-Item $copiaNotas }
}
"$ok correctas, $mal fallos"
if ($mal) { exit 1 }
