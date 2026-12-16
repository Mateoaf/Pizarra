# Pizarra

App nativa de Windows para dibujar sobre la pantalla compartida en Discord. La especificación completa está en `PROMPT.md`; las decisiones tomadas, en `DECISIONES.md`.

## Comandos

Compilador: Zig 0.17.1 en `.venv` (`python -m venv .venv` y `.venv\Scripts\python -m pip install ziglang==0.17.1`).

```
.venv\Scripts\python build.py            # compila build\Pizarra.exe
.venv\Scripts\python build.py test       # núcleo + integración (Pizarra.exe --prueba, pinta en el centro)
.venv\Scripts\python build.py test core  # solo el núcleo
.venv\Scripts\python build.py run        # compila y ejecuta
powershell -ExecutionPolicy Bypass -File tests\entrada_real.ps1   # ratón y teclado inyectados (espera reposo)
```

Compilación a mano:
```
python -m ziglang rc /:auto-includes gnu /c65001 app.rc app.res
python -m ziglang c++ -target x86_64-windows-gnu -std=c++20 -Os -s -municode -Wl,--subsystem,windows <.cpp> app.res -o Pizarra.exe -ld3d11 -ldxgi -ld2d1 -ldwrite -ldcomp -ldwmapi -lole32 -luser32 -lgdi32 -lshell32 -lwindowscodecs -ldxguid
```
- Nunca `-mwindows` (se ignora y abre consola).
- No hay biblioteca de importación x64 de `Magnification.dll`: cargarla con `GetProcAddress`.
- No existe `windows.graphics.capture.h`: capturar con DXGI Desktop Duplication.

## Estructura

```
src/core/   modelo, geometría, deshacer, tiempos, guardado (sin windows.h)
src/app/    ventanas, render, entrada, atajos, captura, ajustes
tests/      ejecutable de pruebas sin framework
spikes/     prototipos desechables de la fase 0
```

## Reglas que no se olvidan

- C++20 + API de Windows, sin frameworks ni dependencias externas. No proponer Visual Studio, .NET, Rust ni SDKs.
- Prioridades: no estorbar > legibilidad a 720p > ligereza (en reposo 0 fotogramas, 0 temporizadores, <60 MB, exe <2 MB) > código simple.
- COM con envoltorio RAII propio; comprobar todos los `HRESULT`.
- Lienzo: `WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOPMOST | WS_EX_TOOLWINDOW`; en modo ratón añadir `WS_EX_TRANSPARENT | WS_EX_LAYERED`. Nunca `HTTRANSPARENT`.
- Lo privado (barra, radial, ajustes, notas, avisos) con `WDA_EXCLUDEFROMCAPTURE`, comprobando el resultado.
- La barra nunca roba el foco; al salir del modo dibujo el foco vuelve a la ventana anterior.
- Per-Monitor DPI v2; trazos en píxeles físicos relativos a su monitor.
- Censura siempre opaca, nunca desenfoque; inmune a tinta temporal y a ocultar.
- Mostrar atajos: solo combinaciones con Ctrl/Alt/Win; nunca registrar pulsaciones.
- Sin red, sin telemetría; los registros no contienen textos, imágenes ni títulos de ventanas.
- No modificar `pizarra.pyw` (prototipo de referencia).
- Commits pequeños en local; nunca subir a un remoto sin permiso.
- Plan corto antes de cada fase; al cerrar, decir qué se probó, qué no y qué debe mirar el usuario.
