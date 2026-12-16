# Decisiones

## Entorno (2026-12-16)

- Windows 11 Pro 10.0.26300 nativo, Python 3.14.3, Zig 0.17.1 en `.venv`.
- Ventana mínima (`spikes/00_hola`) compilada y ejecutada: 60 KB, subsistema GUI, sin consola. La primera compilación tardó ~3 min (Zig prepara sus bibliotecas).
- Cabeceras disponibles: `dcomp.h`, `d2d1_3.h`, `d3d11_4.h`, `dxgi1_6.h`, `dwrite_3.h`, `magnification.h`, `wincodec.h`, `dwmapi.h`.
- Falta la biblioteca de importación x64 de `Magnification.dll`: se carga en tiempo de ejecución con `GetProcAddress`.
- Manifiesto con Per-Monitor DPI v2 y `asInvoker` (sin administrador).

## Fase 0 (2026-12-17)

Prototipo en `spikes/01_lienzo` (`compilar.py`). `Spike.exe --auto` deja `informe.txt`; `Spike.exe` sin argumentos es el modo manual para Discord. `Diana.exe` es el «otro proceso» que cuenta clics. Salvaguardas: `Ctrl+Alt+Q` y cierre a los 60 s en `--auto`, ambos restauran zoom y clics; antes de cada clic sintético se comprueba que el cursor está quieto en su sitio y que la ventana visible bajo él, sin contar el lienzo, es Diana.

Equipo de prueba: portátil, Windows 11 (build 26300), un monitor de 1920×1200 al 125 % y 60 Hz, con Intel Graphics (conectada al panel) y NVIDIA RTX 5060 Laptop.

### Resultados con Desktop Duplication (todavía sin Discord)

| # | Pregunta | Resultado |
|---|---|---|
| 1 | Lienzo transparente con DirectComposition sobre otro programa | **Sí.** El trazo se ve y Diana se ve a través del resto. |
| 2 | Clics a otro proceso al alternar estilos, sin parpadeo | **Sí** en las variantes A, B y C: en modo ratón el clic llega a Diana y en modo dibujo al lienzo. 0 fotogramas sin trazo de ~58 capturados en 20 alternancias por variante. |
| 3 | Captura: trazo sí, barra y radial no | **Sí.** Barra (GDI) y radial (DComp transparente de 200×200): 0 % visibles. Control sin exclusión: barra 84 % y aro 100 %, así que la causa es la exclusión. `SetWindowDisplayAffinity` devuelve 1 y queda en `0x11`. La captura GDI (`CopyFromScreen`) también las omite. |
| 4 | `MagSetFullscreenTransform` en la captura | **Sí** en Desktop Duplication (×3,9 píxeles del trazo con zoom ×2). Funciona sin administrador ni `uiAccess`. **Falta confirmarlo en Discord.** |
| 5 | Consumo | En reposo, en modo ratón: **0 fotogramas, 0 ms de CPU en 5 s, 0 % de GPU**. Dibujando: 56 fotogramas/s (monitor de 60 Hz), 5,5 % de un núcleo y 3,4 % de GPU. |
| 6 | Memoria según la gráfica (proceso limpio, un lienzo de 1920×1200) | Intel: **42 MB** privados y 29 MB de vídeo. NVIDIA: **127 MB** privados y 27 MB de vídeo. |
| 7 | (añadida) ¿Windows trata el lienzo como pantalla completa? | **Sí, sin remedio:** notificaciones en `BUSY` y la barra de tareas deja de estar encima, incluso en modo ratón. **Con `SetProp(hwnd, "NonRudeHWND", TRUE)` no:** notificaciones aceptadas y barra de tareas encima, también con el lienzo activo. Un lienzo 1 px más bajo también lo evita. |

### Decisiones

- **Alternar clics: variante B.** Añadir y quitar `WS_EX_TRANSPARENT | WS_EX_LAYERED` y llamar a `SetLayeredWindowAttributes(255, LWA_ALPHA)` al añadir. A también funcionó, pero una ventana layered sin SLWA puede quedar invisible según la documentación, y B solo cuesta una llamada. C (LAYERED siempre) queda de reserva.
- **`NonRudeHWND` en el lienzo.** Si alguna versión de Windows lo ignora, la reserva es el lienzo 1 px más bajo.
- **Reafirmar `HWND_TOPMOST` (con `SWP_NOACTIVATE`)** del lienzo y de la barra al entrar en modo dibujo y cuando se active otra ventana *topmost*. Visto en la prueba: Diana era *topmost*, al hacerle clic subió por encima del lienzo y lo tapó.
- **Dibujar con la gráfica de bajo consumo** (`EnumAdapterByGpuPreference(MINIMUM_POWER)`). Con la NVIDIA la memoria privada se triplica y queda lejos del objetivo de 60 MB. **Capturar con la gráfica conectada al monitor**, buscando la salida DXGI cuyo `HMONITOR` coincide (aquí la Intel).
- **Foco:** al hacer clic en el lienzo en modo dibujo, este pasa a primer plano. `SetForegroundWindow(anterior)` al volver a modo ratón funciona, tanto tras los clics como desde el atajo global.
- **Memoria:** 42 MB con un lienzo, casi todo de los controladores D3D/D2D. El margen hasta 60 MB es corto: crear lienzos solo donde se dibuja y liberarlos cuando no haya anotaciones (punto 7).
- **Nada de contadores PDH en la app:** solo abrirlos costó unos 0,5 s de CPU. En el prototipo, la GPU se mide aparte de la CPU.
- **Zoom en vivo:** pendiente de Discord. Si Discord lo muestra, entra en la fase 3; si no, se descarta.

### Lecciones de las pruebas

- Las pruebas que mueven el ratón esperan a que Windows lleve 15 s sin entrada del usuario (`GetLastInputInfo`). Dos pasadas abortaron, como debían, porque el ratón se movió o el botón estaba pulsado.
- Una ventana *topmost* de otro proceso que se activa tapa el lienzo. En las pruebas de píxeles hay que reordenar las ventanas tras cada clic.
- No se ha medido fluidez con 500 trazos a 2560×1600: no hay ese monitor y el prototipo repinta todo. Queda para la fase 1, con la textura de trazos terminados.

### Prueba en Discord

El 2026-12-17 el usuario dio la fase 0 por buena sin repetir la lista de comprobación en Discord. Lo que solo está validado con Desktop Duplication: que la barra y el radial no salgan en Discord y que el zoom en vivo se vea. Si en uso real se ve la barra, revisar primero esto.

## Fase 1 (2026-12-17)

- **Capas del lienzo:** tres visuales de DirectComposition con `IDCompositionVirtualSurface`: trazos fijos, tinta temporal y trazo en curso. Las superficies virtuales solo reservan memoria en las zonas dibujadas y conservan lo que no se repinta, así que hacen de «textura de trazos terminados» y cada cambio repinta solo su rectángulo.
- **Desvanecido de la tinta temporal:** animación de opacidad de DirectComposition (`IDCompositionEffectGroup`) sobre la capa temporal. La ejecuta DWM: ningún repintado ni temporizador durante el fundido, solo un temporizador de un disparo para cada cambio de fase. Con «reducir animaciones», desaparece sin fundido.
- **Entrada:** `EnableMouseInPointer` y `GetPointerInfoHistory`, para recuperar los puntos que Windows agrupa, con ratón y con lápiz. El ritmo de pintado se ajusta al refresco con `DwmFlush` solo mientras se dibuja.
- **Grosor:** se elige en «píxeles a 720p» (2 a 16, por defecto 4) y se convierte a píxeles físicos del monitor con `min(1280/ancho, 720/alto)`. Así, cualquier grosor mide al menos 2 px tras reducir a 720p. El borde de contraste es de `max(1 px a 720p, 0,3 × grosor)`: oscuro para colores claros y blanco para colores oscuros.
- **Subrayador:** se pinta opaco dentro de una capa de Direct2D con opacidad 0,4, así un trazo no se oscurece al cruzarse consigo mismo.
- **Flecha curva:** si el recorrido se aparta de la recta entre los extremos más de `max(12 px, 8 % del largo)`, la flecha sigue el trazo suavizado y la punta toma la dirección final.
- **Historial:** global para todos los monitores. «Borrar todo» es una acción que se puede deshacer. Al caducar, la tinta temporal sale del documento y del historial.
- **Ajustes:** `%APPDATA%\Pizarra\ajustes.txt`, con líneas `clave=valor`. Hasta la fase 4, los atajos ocupados se cambian editando ese archivo; la bandeja tiene «Abrir ajustes».
- **Modo dibujo por monitor:** solo el monitor del cursor pasa a dibujo; los demás siguen en modo ratón. Solo existe lienzo en los monitores con anotaciones o en el que se dibuja; al quedarse vacío en modo ratón se destruye.
- **Dibujo momentáneo:** `RegisterHotKey` y, mientras la tecla siga pulsada, se consulta `GetAsyncKeyState` cada 30 ms. Si se suelta antes de 0,35 s, alterna; si no, vuelve al ratón al soltar (o al acabar el trazo en curso).
- **Atajos en modo dibujo (fase 1):** `1`–`4` herramientas, `T` tinta temporal, `Ctrl+Z`/`Ctrl+Y`, `Supr` borrar todo, `Esc` cerrar menú o volver al ratón, rueda para el grosor.
- **Subrayador:** tres veces el grosor del lápiz, sin borde de contraste.
- **Elegir herramienta o color en la barra** entra en modo dibujo: es lo que se quiere al pulsarlo.
- **Ajustes vivos:** la app vigila la carpeta de ajustes con `FindFirstChangeNotification` dentro de `MsgWaitForMultipleObjectsEx` (sin temporizadores) y aplica los cambios al guardar el archivo.
- **Fallo inesperado:** un filtro de excepciones oculta los lienzos y termina el proceso, para que nada se quede tapando la pantalla.
- **Pérdida del dispositivo:** se reconstruyen dispositivo, lienzos y barra desde la escena, que vive en memoria aparte de las texturas. La prueba de integración fuerza la reconstrucción y comprueba los píxeles.
- **`--ver-en-captura`:** opción de desarrollo que no excluye la barra de la captura, para poder fotografiarla. No es para el uso normal.
- **Presión del lápiz:** aplazada; la fase 1 dibuja con grosor fijo.
- **Pruebas:** `build.py test` pasa el núcleo y `Pizarra.exe --prueba` (dibuja en una zona gris del centro, sin tocar ratón ni teclado). `tests\entrada_real.ps1` prueba con ratón y teclado inyectados sobre la app real; espera 10 s sin uso y aborta si el lienzo no está bajo el cursor antes de pulsar.
- **Medidas (Intel, 1920×1200 al 125 %):** exe de 352 KB; 44,5 MB privados al arrancar y 46,1 MB en reposo tras dibujar; 0 ms de CPU en 3 s de reposo; ni pintados ni temporizadores en reposo.
