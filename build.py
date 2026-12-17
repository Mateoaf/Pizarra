"""Compila, prueba o ejecuta Pizarra con un solo comando.

    .venv\\Scripts\\python build.py           compila build\\Pizarra.exe
    .venv\\Scripts\\python build.py test      compila y pasa las pruebas (núcleo + integración)
    .venv\\Scripts\\python build.py test core solo las pruebas del núcleo
    .venv\\Scripts\\python build.py run       compila y ejecuta
    .venv\\Scripts\\python build.py dist      compila la versión para repartir: dist\\Pizarra.exe, su huella SHA-256
                                            y los manifiestos de winget (dist\\winget)
    .venv\\Scripts\\python build.py huella    rehace la huella y los manifiestos de un dist\\Pizarra.exe ya firmado
    .venv\\Scripts\\python build.py icono     rehace src\\app\\app.ico (solo si cambia el dibujo)

El repositorio público sale de la variable PIZARRA_REPO («usuario/nombre»); por defecto, el de REPOSITORIO.
"""
import concurrent.futures
import hashlib
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import zlib

RAIZ = os.path.dirname(os.path.abspath(__file__))
SALIDA = os.path.join(RAIZ, "build")
DIST = os.path.join(RAIZ, "dist")
# Dónde se publica: las direcciones de los manifiestos de winget salen de aquí.
REPOSITORIO = os.environ.get("PIZARRA_REPO", "Mateoaf/Pizarra")
ZIG = [sys.executable, "-m", "ziglang"]
OPCIONES = ["-target", "x86_64-windows-gnu", "-std=c++20", "-Os", "-Wall", "-Wextra",
            "-Wno-unused-parameter", "-Wno-missing-field-initializers", "-fno-exceptions",
            "-ffunction-sections", "-fdata-sections"]
BIBLIOTECAS = ["-ld3d11", "-ldxgi", "-ld2d1", "-ldwrite", "-ldcomp", "-ldwmapi", "-lole32",
               "-luser32", "-lgdi32", "-lshell32", "-lwindowscodecs", "-ldxguid", "-lshcore",
               "-ladvapi32"]


def fuentes(*carpetas):
    lista = []
    for c in carpetas:
        d = os.path.join(RAIZ, c)
        lista += [os.path.join(d, f) for f in sorted(os.listdir(d)) if f.endswith(".cpp")]
    return lista


def cabecera_mas_reciente():
    t = 0
    for base, _, archivos in os.walk(os.path.join(RAIZ, "src")):
        for f in archivos:
            if f.endswith(".h"):
                t = max(t, os.path.getmtime(os.path.join(base, f)))
    return t


def compilar_objeto(cpp, extra):
    rel = os.path.relpath(cpp, RAIZ).replace(os.sep, "_").replace(".cpp", ".o")
    obj = os.path.join(SALIDA, "obj", rel)
    if os.path.exists(obj) and os.path.getmtime(obj) > max(os.path.getmtime(cpp), cabecera_mas_reciente()):
        return obj, "", True
    r = subprocess.run(ZIG + ["c++", "-c", *OPCIONES, *extra, "-I", os.path.join(RAIZ, "src"), cpp, "-o", obj],
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode and os.path.exists(obj):
        os.remove(obj)
    return obj, r.stdout + r.stderr, r.returncode == 0


def compilar(cpps, extra=()):
    os.makedirs(os.path.join(SALIDA, "obj"), exist_ok=True)
    objs, fallos = [], False
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count()) as ex:
        for obj, salida, ok in ex.map(lambda c: compilar_objeto(c, extra), cpps):
            objs.append(obj)
            if salida:
                print(salida)
            fallos = fallos or not ok
    if fallos:
        sys.exit("Error de compilación.")
    return objs


def enlazar(objs, exe, extra):
    nuevo = exe + ".nuevo"
    r = subprocess.run(ZIG + ["c++", "-target", "x86_64-windows-gnu", "-s", "-Wl,--gc-sections", *objs, *extra,
                              "-o", nuevo], capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode:
        print(r.stdout + r.stderr)
        sys.exit("Error de enlace.")
    # Sin la fecha de enlace en la cabecera: el mismo código da el mismo ejecutable y la misma huella SHA-256.
    with open(nuevo, "r+b") as f:
        f.seek(0x3C)
        pe = struct.unpack("<I", f.read(4))[0]
        f.seek(pe + 8)
        f.write(b"\0\0\0\0")
    # Si el exe está abierto, Windows no deja sobrescribirlo, pero sí cambiarle el nombre: el abierto sigue
    # funcionando como .viejo y el nuevo ocupa su sitio.
    try:
        os.replace(nuevo, exe)
    except PermissionError:
        viejo = exe + ".viejo"
        try:
            if os.path.exists(viejo):
                os.remove(viejo)
            os.replace(exe, viejo)
        except OSError:
            sys.exit(f"No puedo sustituir {exe}: está abierto y queda otro {viejo} abierto también.")
        os.replace(nuevo, exe)
        print(f"{os.path.basename(exe)} estaba abierto: la copia abierta sigue como {os.path.basename(viejo)}.")


def dibujar_icono(n):
    """El icono de la app (MakeAppIcon en src/app/icons.cpp), con el mismo dibujo: RGBA sin premultiplicar."""
    px = [[0.0, 0.0, 0.0, 0.0] for _ in range(n * n)]  # r, g, b premultiplicados (0..255) y alfa (0..1)

    def forma(argb, sdf):
        sa = ((argb >> 24) & 255) / 255
        sc = ((argb >> 16) & 255, (argb >> 8) & 255, argb & 255)
        for y in range(n):
            for x in range(n):
                cover = 0.5 - sdf(x + 0.5, y + 0.5)
                if cover <= 0:
                    continue
                a = sa * min(cover, 1.0)
                d = px[y * n + x]
                d[0], d[1], d[2] = (sc[i] * a + d[i] * (1 - a) for i in range(3))
                d[3] = a + d[3] * (1 - a)

    def capsula(ax, ay, bx, by, r, argb):
        dx, dy = bx - ax, by - ay
        len2 = dx * dx + dy * dy

        def sdf(x, y):
            qx, qy = x - ax, y - ay
            t = min(max((qx * dx + qy * dy) / len2, 0.0), 1.0) if len2 > 0 else 0.0
            return math.hypot(qx - dx * t, qy - dy * t) - r
        forma(argb, sdf)

    def rectangulo(l, t, r, b, rad, argb):
        cx, cy, hx, hy = (l + r) / 2, (t + b) / 2, (r - l) / 2 - rad, (b - t) / 2 - rad

        def sdf(x, y):
            qx, qy = abs(x - cx) - hx, abs(y - cy) - hy
            return math.hypot(max(qx, 0), max(qy, 0)) + min(max(qx, qy), 0) - rad
        forma(argb, sdf)

    k = n / 32
    rectangulo(1 * k, 1 * k, 31 * k, 31 * k, 7 * k, 0xFF202124)
    capsula(9 * k, 23 * k, 23 * k, 9 * k, 4.2 * k, 0xFF111111)
    capsula(9 * k, 23 * k, 23 * k, 9 * k, 2.6 * k, 0xFFFFD60A)
    capsula(24 * k, 24 * k, 24 * k, 24 * k, 2.4 * k, 0xFF00D8FF)
    rgba = bytearray()
    for r, g, b, a in px:
        if a <= 0:
            rgba += b"\0\0\0\0"
        else:
            rgba += bytes(min(255, round(c / a)) for c in (r, g, b)) + bytes([round(a * 255)])
    return rgba


def generar_icono(ruta):
    """app.ico con varios tamaños (el de 256 en PNG), para que el Explorador enseñe el icono de la app."""
    imagenes = []
    for n in (16, 20, 24, 32, 40, 48, 64, 256):
        rgba = dibujar_icono(n)
        if n == 256:
            filas = b"".join(b"\0" + bytes(rgba[y * n * 4:(y + 1) * n * 4]) for y in range(n))
            def trozo(tipo, datos):
                return struct.pack(">I", len(datos)) + tipo + datos + struct.pack(">I", zlib.crc32(tipo + datos))
            datos = (b"\x89PNG\r\n\x1a\n" + trozo(b"IHDR", struct.pack(">IIBBBBB", n, n, 8, 6, 0, 0, 0)) +
                     trozo(b"IDAT", zlib.compress(filas, 9)) + trozo(b"IEND", b""))
        else:
            bgra = bytearray()
            for y in reversed(range(n)):  # de abajo arriba
                for x in range(n):
                    r, g, b, a = rgba[(y * n + x) * 4:(y * n + x) * 4 + 4]
                    bgra += bytes((b, g, r, a))
            mascara = bytes(((n + 31) // 32) * 4 * n)
            datos = struct.pack("<IiiHHIIiiII", 40, n, 2 * n, 1, 32, 0, len(bgra) + len(mascara), 0, 0, 0, 0) + bgra + mascara
        imagenes.append((n, datos))
    cabecera = struct.pack("<HHH", 0, 1, len(imagenes))
    desplazamiento = 6 + 16 * len(imagenes)
    entradas, cuerpo = b"", b""
    for n, datos in imagenes:
        entradas += struct.pack("<BBBBHHII", n % 256, n % 256, 0, 0, 1, 32, len(datos), desplazamiento + len(cuerpo))
        cuerpo += datos
    with open(ruta, "wb") as f:
        f.write(cabecera + entradas + cuerpo)


def compilar_app():
    rc, res = os.path.join(RAIZ, "src", "app", "app.rc"), os.path.join(SALIDA, "app.res")
    os.makedirs(SALIDA, exist_ok=True)
    # El icono (src/app/app.ico) se guarda hecho: generarlo en cada compilación daba bytes distintos según la
    # versión de Python, porque el PNG de 256 lo comprime zlib. Se rehace a propósito con «build.py icono».
    subprocess.run(ZIG + ["rc", "/:auto-includes", "gnu", "/c65001", rc, res], check=True, cwd=os.path.dirname(rc))
    objs = compilar(fuentes("src/core", "src/app"), ["-municode"])
    exe = os.path.join(SALIDA, "Pizarra.exe")
    enlazar(objs + [res], exe, ["-municode", "-Wl,--subsystem,windows", *BIBLIOTECAS])
    print(f"build\\Pizarra.exe: {os.path.getsize(exe) / 1024:.0f} KB")
    return exe


def compilar_pruebas():
    objs = compilar(fuentes("src/core", "tests"))
    exe = os.path.join(SALIDA, "pruebas.exe")
    enlazar(objs, exe, [])
    return exe


def importaciones(ruta):
    """Bibliotecas que importa un PE de 64 bits (también las de carga diferida)."""
    with open(ruta, "rb") as f:
        b = f.read()
    pe = struct.unpack_from("<I", b, 0x3C)[0]
    nsec, opt_size = struct.unpack_from("<H", b, pe + 6)[0], struct.unpack_from("<H", b, pe + 20)[0]
    opt = pe + 24
    secs = [struct.unpack_from("<IIII", b, opt + opt_size + 40 * i + 8) for i in range(nsec)]  # vsize, va, rawsize, raw

    def desplaz(rva):
        for vsize, va, rawsize, raw in secs:
            if va <= rva < va + max(vsize, rawsize):
                return rva - va + raw
        raise ValueError("RVA fuera de las secciones")

    def nombre(rva):
        o = desplaz(rva)
        return b[o:b.index(b"\0", o)].decode("ascii").lower()
    dlls = set()
    imp = struct.unpack_from("<I", b, opt + 112 + 8)[0]
    if imp:
        o = desplaz(imp)
        while struct.unpack_from("<I", b, o + 12)[0]:
            dlls.add(nombre(struct.unpack_from("<I", b, o + 12)[0]))
            o += 20
    dif = struct.unpack_from("<I", b, opt + 112 + 13 * 8)[0]
    if dif:
        o = desplaz(dif)
        while struct.unpack_from("<I", b, o + 4)[0]:
            dlls.add(nombre(struct.unpack_from("<I", b, o + 4)[0]))
            o += 32
    return sorted(dlls)


def distribuir():
    """dist\\Pizarra.exe: el mismo ejecutable de build.py, comprobado, con su huella SHA-256 al lado."""
    exe = compilar_app()
    tam = os.path.getsize(exe)
    if tam >= 2 * 1024 * 1024:
        sys.exit(f"El ejecutable pasa de 2 MB ({tam / 1024:.0f} KB).")
    # Solo bibliotecas que trae Windows (nada que haya que instalar aparte, como el runtime de Visual C++).
    sistema = {"advapi32.dll", "d2d1.dll", "d3d11.dll", "dcomp.dll", "dwmapi.dll", "dwrite.dll", "dxgi.dll",
               "gdi32.dll", "kernel32.dll", "ole32.dll", "oleaut32.dll", "shcore.dll", "shell32.dll", "user32.dll",
               "windowscodecs.dll", "comdlg32.dll", "uxtheme.dll", "psapi.dll", "msvcrt.dll", "ntdll.dll", "shlwapi.dll",
               "comctl32.dll", "winmm.dll", "imm32.dll", "version.dll", "propsys.dll"}
    dlls = importaciones(exe)
    ajenas = [d for d in dlls if d not in sistema and not d.startswith("api-ms-win-")]
    print("Importa: " + ", ".join(dlls))
    if ajenas:
        sys.exit(f"Importa bibliotecas que no son de Windows: {ajenas}")
    version = version_de_la_app()
    # En GitHub Actions, la etiqueta que publica (v1.0.0) tiene que coincidir con la versión de app.rc.
    if os.environ.get("GITHUB_REF_TYPE") == "tag" and os.environ.get("GITHUB_REF_NAME") != "v" + version:
        sys.exit(f"La etiqueta {os.environ.get('GITHUB_REF_NAME')} no coincide con la versión de app.rc ({version}).")
    os.makedirs(DIST, exist_ok=True)
    destino = os.path.join(DIST, "Pizarra.exe")
    shutil.copyfile(exe, destino)
    print(f"dist\\Pizarra.exe: {tam / 1024:.0f} KB")
    huella_y_manifiestos()
    if os.environ.get("GITHUB_ACTIONS"):
        print("[SIN PROBAR] En GitHub Actions no se arranca la app (no hay escritorio en el que dibujar).")
    else:
        probar_ruta_rara(destino)


def version_de_la_app():
    with open(os.path.join(RAIZ, "src", "app", "app.rc"), encoding="utf-8") as f:
        m = re.search(r'VALUE "FileVersion", "(\d+\.\d+\.\d+)"', f.read())
    if not m:
        sys.exit("No encuentro FileVersion en app.rc.")
    return m.group(1)


def huella_y_manifiestos():
    """Pizarra.exe.sha256 y los tres manifiestos de winget para el dist\\Pizarra.exe que haya (firmado o no)."""
    exe = os.path.join(DIST, "Pizarra.exe")
    if not os.path.exists(exe):
        sys.exit("No hay dist\\Pizarra.exe: primero, build.py dist.")
    with open(exe, "rb") as f:
        huella = hashlib.sha256(f.read()).hexdigest().upper()
    with open(os.path.join(DIST, "Pizarra.exe.sha256"), "w", encoding="ascii", newline="\r\n") as f:
        f.write(f"{huella}  Pizarra.exe\n")
    print(f"SHA-256: {huella}")
    carpeta = manifiestos_winget(version_de_la_app(), huella)
    print(f"Manifiestos de winget en {os.path.relpath(carpeta, RAIZ)}")


def manifiestos_winget(version, huella):
    """Los tres archivos que se envían a microsoft/winget-pkgs, en la misma ruta que tendrán allí."""
    usuario = REPOSITORIO.split("/")[0]
    paquete = f"{usuario}.Pizarra"
    web = f"https://github.com/{REPOSITORIO}"
    carpeta = os.path.join(DIST, "winget", "manifests", usuario[0].lower(), usuario, "Pizarra", version)
    if os.path.isdir(os.path.join(DIST, "winget")):
        shutil.rmtree(os.path.join(DIST, "winget"))
    os.makedirs(carpeta)
    esquema = "1.10.0"
    comun = f"PackageIdentifier: {paquete}\nPackageVersion: {version}\n"
    archivos = {
        f"{paquete}.yaml": (
            f"# yaml-language-server: $schema=https://aka.ms/winget-manifest.version.{esquema}.schema.json\n\n"
            f"{comun}DefaultLocale: en-US\nManifestType: version\nManifestVersion: {esquema}\n"),
        f"{paquete}.installer.yaml": (
            f"# yaml-language-server: $schema=https://aka.ms/winget-manifest.installer.{esquema}.schema.json\n\n"
            f"{comun}"
            "MinimumOSVersion: 10.0.19041.0\n"  # Windows 10 2004: lo pide WDA_EXCLUDEFROMCAPTURE
            "InstallerType: portable\n"
            "Commands:\n- pizarra\n"
            "Installers:\n"
            "- Architecture: x64\n"
            f"  InstallerUrl: {web}/releases/download/v{version}/Pizarra.exe\n"
            f"  InstallerSha256: {huella}\n"
            f"ManifestType: installer\nManifestVersion: {esquema}\n"),
        f"{paquete}.locale.en-US.yaml": (
            f"# yaml-language-server: $schema=https://aka.ms/winget-manifest.defaultLocale.{esquema}.schema.json\n\n"
            f"{comun}"
            "PackageLocale: en-US\n"
            f"Publisher: {usuario}\n"
            f"PublisherUrl: https://github.com/{usuario}\n"
            f"PublisherSupportUrl: {web}/issues\n"
            f"Author: {usuario}\n"
            "PackageName: Pizarra\n"
            f"PackageUrl: {web}\n"
            "License: MIT\n"
            f"LicenseUrl: {web}/blob/main/LICENSE\n"
            f"Copyright: Copyright (c) 2026 {usuario}\n"
            "ShortDescription: Draw, point and censor on top of your screen while you share it on Discord, Meet, Teams, Zoom or OBS.\n"
            "Description: |-\n"
            "  Pizarra is a tiny native app (under 1 MB) for drawing over the screen you share.\n"
            "  The audience sees your strokes, censor boxes, spotlight, laser and zoom; the toolbar, menus, settings\n"
            "  and your private notes are hidden from the capture. No network, no telemetry, nothing running while idle.\n"
            "Moniker: pizarra\n"
            "Tags:\n- annotation\n- discord\n- drawing\n- presentation\n- screen-annotation\n- screen-sharing\n"
            "- whiteboard\n- zoom\n"
            f"ReleaseNotesUrl: {web}/releases/tag/v{version}\n"
            f"ManifestType: defaultLocale\nManifestVersion: {esquema}\n"),
    }
    for nombre_archivo, texto in archivos.items():
        with open(os.path.join(carpeta, nombre_archivo), "w", encoding="utf-8", newline="\n") as f:
            f.write(texto)
    return carpeta


def probar_ruta_rara(exe):
    """Arranca una copia desde una carpeta con espacios y acentos y la cierra en orden (WM_CLOSE, como «Salir»)."""
    import tempfile
    import time
    en_marcha = subprocess.run(["tasklist", "/FI", "IMAGENAME eq Pizarra.exe", "/NH"], capture_output=True, text=True)
    if "Pizarra.exe" in en_marcha.stdout:
        print("[SIN PROBAR] Hay una Pizarra abierta: la prueba de la carpeta con espacios y acentos necesita cerrarla.")
        return
    base = tempfile.mkdtemp()
    carpeta = os.path.join(base, "Carpeta con espacios ñandú á")
    os.makedirs(carpeta)
    copia = os.path.join(carpeta, "Pizarra.exe")
    shutil.copyfile(exe, copia)
    registro = os.path.join(os.environ.get("APPDATA", ""), "Pizarra", "registro.txt")
    if os.path.exists(registro):
        os.remove(registro)
    p = subprocess.Popen([copia])
    lista = False
    try:
        for _ in range(50):
            time.sleep(0.1)
            if os.path.exists(registro):
                with open(registro, encoding="utf-8", errors="replace") as f:
                    if "Lista en" in f.read():
                        lista = True
                        break
        subprocess.run(["taskkill", "/PID", str(p.pid)], capture_output=True)
        codigo = p.wait(5)
    except subprocess.TimeoutExpired:
        p.kill()
        codigo = None
    finally:
        shutil.rmtree(base, ignore_errors=True)
    if not lista or codigo != 0:
        sys.exit(f"Desde una carpeta con espacios y acentos: arranca {lista}, cierra con código {codigo}.")
    print("[OK] Arranca desde una carpeta con espacios y acentos y se cierra en orden")


def main():
    # Con la salida redirigida a un archivo, Windows usaría su página de códigos y fallaría con los acentos.
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    orden = sys.argv[1] if len(sys.argv) > 1 else "build"
    if orden == "build":
        compilar_app()
    elif orden == "test":
        pruebas = compilar_pruebas()
        r = subprocess.run([pruebas])
        if r.returncode:
            sys.exit("Fallan las pruebas del núcleo.")
        if "core" in sys.argv[2:]:
            return
        exe = compilar_app()
        informe = os.path.join(SALIDA, "prueba_integracion.txt")
        r = subprocess.run([exe, "--prueba", "--informe", informe])
        with open(informe, encoding="utf-8") as f:
            print(f.read())
        # Privacidad: el registro no lleva el texto de la ventana «secreta» ni el de las notas que escribe la prueba.
        registro = os.path.join(os.environ.get("APPDATA", ""), "Pizarra", "registro.txt")
        with open(registro, encoding="utf-8", errors="replace") as f:
            texto = f.read()
        fugas = [t for t in ("clave 1234", "Guion: 1)", "saludo") if t in texto]
        print("[OK] El registro no contiene textos de la prueba" if not fugas else f"[FALLO] El registro contiene: {fugas}")
        if r.returncode or fugas:
            sys.exit("Fallan las pruebas de integración.")
    elif orden == "run":
        subprocess.Popen([compilar_app()])
    elif orden == "dist":
        distribuir()
    elif orden == "huella":
        huella_y_manifiestos()
    elif orden == "icono":
        generar_icono(os.path.join(RAIZ, "src", "app", "app.ico"))
        print("src\\app\\app.ico rehecho: guárdalo en un commit.")
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
