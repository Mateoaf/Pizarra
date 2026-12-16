# Decisiones

## Entorno (2026-12-16)

- Windows 11 Pro 10.0.26300 nativo, Python 3.14.3, Zig 0.17.1 en `.venv`.
- Ventana mínima (`spikes/00_hola`) compilada y ejecutada: 60 KB, subsistema GUI, sin consola. La primera compilación tardó ~3 min (Zig prepara sus bibliotecas).
- Cabeceras disponibles: `dcomp.h`, `d2d1_3.h`, `d3d11_4.h`, `dxgi1_6.h`, `dwrite_3.h`, `magnification.h`, `wincodec.h`, `dwmapi.h`.
- Falta la biblioteca de importación x64 de `Magnification.dll`: se carga en tiempo de ejecución con `GetProcAddress`.
- Manifiesto con Per-Monitor DPI v2 y `asInvoker` (sin administrador).

## Fase 0

_Pendiente._
