"""Compila, prueba o ejecuta Pizarra con un solo comando.

    .venv\\Scripts\\python build.py           compila build\\Pizarra.exe
    .venv\\Scripts\\python build.py test      compila y pasa las pruebas (núcleo + integración)
    .venv\\Scripts\\python build.py test core solo las pruebas del núcleo
    .venv\\Scripts\\python build.py run       compila y ejecuta
"""
import concurrent.futures
import os
import subprocess
import sys

RAIZ = os.path.dirname(os.path.abspath(__file__))
SALIDA = os.path.join(RAIZ, "build")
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
    r = subprocess.run(ZIG + ["c++", "-target", "x86_64-windows-gnu", "-s", "-Wl,--gc-sections", *objs, *extra,
                              "-o", exe], capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode:
        print(r.stdout + r.stderr)
        sys.exit("Error de enlace.")


def compilar_app():
    rc, res = os.path.join(RAIZ, "src", "app", "app.rc"), os.path.join(SALIDA, "app.res")
    os.makedirs(SALIDA, exist_ok=True)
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


def main():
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
        if r.returncode:
            sys.exit("Fallan las pruebas de integración.")
    elif orden == "run":
        subprocess.Popen([compilar_app()])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
