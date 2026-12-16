# Pizarra: la mejor app para dibujar sobre la pantalla que compartes en Discord

Vas a construir una app nativa de Windows de principio a fin. Lee este documento entero antes de escribir código. Trabaja por fases, en orden, y no pases a la siguiente hasta cumplir su criterio de salida.

## 1. Objetivo

Quien comparte pantalla en Discord dibuja, señala y amplía sobre cualquier programa, y quienes miran lo ven con claridad a pesar de la compresión de vídeo. La app no se nota hasta que hace falta.

**Usuario:** una persona en Windows 11 que comparte código, navegador, vídeos, imágenes, presentaciones y clases. Teclado español. Puede tener varios monitores con escalados distintos.

**Principios, por orden de prioridad**
1. Nunca estorbar: activar, dibujar y volver al programa cuesta una sola pulsación.
2. Que se lea: todo trazo se distingue en un directo a 720p, sobre fondo claro u oscuro.
3. Ligera y rápida: un solo `.exe` pequeño, poca memoria, y en reposo no repinta ni gasta CPU. Ante la duda entre una función vistosa y el consumo, gana el consumo.
4. Código simple: muchas funciones, arquitectura pequeña. Sin abstracciones para necesidades futuras.

**Fuera de alcance:** que dibujen los espectadores, juegos en pantalla completa exclusiva, macOS, Linux, instaladores, cuentas, nube, telemetría y cualquier modificación, inyección o automatización del cliente de Discord.

## 2. Referencia

Si existe `pizarra.pyw` en esta carpeta, es un prototipo funcional en Python y PySide6. Úsalo para entender el comportamiento esperado (modos, atajos, tinta temporal, numeración, foco), no como código que traducir línea a línea. No lo modifiques.

## 3. Tecnología

**C++20 nativo con la API de Windows, sin frameworks.** El usuario no quiere instalar Visual Studio, .NET, Rust ni ningún SDK: no los propongas.

- **Compilador:** Zig como compilador de C++, instalado con `pip` en un entorno virtual de esta carpeta, sin permisos de administrador. Hazlo tú:
  ```
  python -m venv .venv
  .venv\Scripts\python -m pip install ziglang==0.17.1
  ```
  La primera compilación puede tardar más de un minuto, porque prepara sus bibliotecas; las siguientes son rápidas.
- **Opciones que ya se han comprobado** compilando para Windows:
  ```
  python -m ziglang rc /:auto-includes gnu /c65001 app.rc app.res
  python -m ziglang c++ -target x86_64-windows-gnu -std=c++20 -Os -s -municode -Wl,--subsystem,windows <archivos .cpp> app.res -o Pizarra.exe
      -ld3d11 -ldxgi -ld2d1 -ldwrite -ldcomp -ldwmapi -lole32 -luser32 -lgdi32 -lshell32 -lwindowscodecs -ldxguid
  ```
  No uses `-mwindows`: este compilador lo ignora y se abriría una consola.
- **Dibujo:** Direct3D 11, Direct2D, DirectWrite y DirectComposition.
- **Captura del monitor** (zoom, copiar, pruebas): DXGI Desktop Duplication. Las cabeceras de este compilador no traen `windows.graphics.capture.h`; no dependas de ella.
- **Barra, menú radial y ajustes:** dibujados con el mismo Direct2D. Sin WPF, Qt, Electron ni vistas web.
- **PNG:** Windows Imaging Component. **Ajustes y sesiones:** un formato de texto sencillo.
- Sin dependencias externas. Si crees que una es imprescindible, pregunta antes.
- Punteros COM con un envoltorio RAII propio y mínimo. Comprueba todos los `HRESULT`.

Sistema mínimo: Windows 10 2004, necesario para ocultar ventanas en la captura.

**Estructura**

```
src/core/    modelo, geometría, deshacer, tiempos, guardado (sin windows.h)
src/app/     ventanas, render, entrada, atajos, captura, ajustes
tests/       un ejecutable de pruebas sencillo, sin framework
build.py     compila, prueba o ejecuta con un solo comando
```

## 4. Cómo deben funcionar las ventanas

| Ventana | La ve el público | Recibe clics |
|---|---|---|
| Lienzo (una por monitor activo) | Sí | Solo en modo dibujo |
| Notas privadas | No | Solo al escribirlas |
| Barra, menú radial, ajustes y avisos | No | Sí |

Crea cada ventana cuando haga falta y libera sus recursos al cerrarla.

- El lienzo usa `WS_EX_NOREDIRECTIONBITMAP`, `WS_EX_TOPMOST` y `WS_EX_TOOLWINDOW`. En modo ratón se añaden los estilos para que los clics lleguen a **otros procesos** (`WS_EX_TRANSPARENT` junto con `WS_EX_LAYERED`); en modo dibujo se quitan. `HTTRANSPARENT` no sirve: solo funciona entre ventanas del mismo hilo.
- Lo que el público no debe ver usa `SetWindowDisplayAffinity` con `WDA_EXCLUDEFROMCAPTURE`. Comprueba el valor devuelto y avisa al usuario si falla.
- La barra queda siempre por encima del lienzo y nunca roba el foco al programa activo.
- Al salir del modo dibujo, el foco vuelve a la ventana que lo tenía.
- Evita que Windows trate el lienzo como un programa a pantalla completa: puede ocultar la barra de tareas o silenciar notificaciones.
- Per-Monitor DPI v2. Los trazos se guardan en píxeles físicos relativos a su monitor.
- La app funciona sin permisos de administrador.

## 5. Funciones

### 5.1 Modos
- **Ratón:** las anotaciones siguen visibles y los clics pasan al programa de debajo.
- **Dibujo:** el ratón o el lápiz dibujan. Se entra en el monitor donde está el cursor, y los demás siguen utilizables.
- **Dibujo momentáneo:** mantener pulsado el atajo global dibuja solo mientras se mantiene; una pulsación corta alterna el modo.
- **Ocultar o mostrar** todas las anotaciones sin borrarlas.

### 5.2 Herramientas
1. **Lápiz** con suavizado de curvas y presión si hay lápiz digital.
2. **Subrayador** translúcido. Un mismo trazo no se oscurece al cruzarse consigo mismo.
3. **Flecha**, también curva si el trazo es curvo.
4. **Rectángulo**, con esquinas rectas o redondeadas.
5. **Números** 1, 2, 3… con cada clic. Arrastrar desde el número añade una flecha. Deshacer libera el número.
6. **Foco:** oscurece todo salvo un círculo o rectángulo que sigue al cursor. Funciona también en modo ratón, para poder usar el programa mientras tanto.
7. **Elipse** y **línea**.
8. **Texto:** escribir directamente, varias líneas, con opción de fuente monoespaciada y fondo.
9. **Borrador** de trazos completos.
10. **Seleccionar:** mover, redimensionar, cambiar color, duplicar y eliminar.
11. **Láser:** estela luminosa que sigue al cursor sin pulsar y no deja rastro.
12. **Censura:** rectángulo opaco para tapar claves o datos personales. Siempre opaco; nunca desenfoque, porque puede revertirse. No le afectan ni la tinta temporal ni «Ocultar anotaciones», y pide confirmación antes de eliminarse con «Borrar todo».

### 5.3 Ayudas al dibujar
- `Mayús`: líneas a 0, 45 o 90 grados, cuadrados y círculos perfectos.
- **Forma inteligente:** mantener quieto el cursor al final de un trazo a mano alzada lo convierte en línea, flecha, rectángulo o elipse. `Ctrl+Z` recupera el trazo original.
- **Tinta temporal** para cualquier herramienta salvo la censura: se desvanece con suavidad tras 2,5 s (configurable). El tiempo cuenta desde el final del último trazo, para que un dibujo de varios trazos desaparezca junto.
- **Deshacer y rehacer** para todas las acciones, incluido «Borrar todo».
- Grosor con la rueda y una vista previa del tamaño en el cursor.

### 5.4 Legibilidad en Discord
- Borde de contraste automático en todos los trazos, números y textos, salvo el subrayador.
- Paleta inicial: amarillo, cian, verde, naranja, blanco y negro. Amarillo por defecto. Evita el rojo fino: se emborrona al comprimir.
- Grosor mínimo calculado para que se distinga al reducir el monitor a 720p.
- **Vista del espectador:** ventana privada con la captura reducida a 720p, para comprobar qué se lee.

### 5.5 Zoom
- **Zoom congelado (obligatorio):** captura el monitor, lo muestra ampliado alrededor del cursor con animación suave y permite moverse y dibujar encima. Rueda para ampliar, `Esc` para salir.
- **Zoom en vivo (solo si la fase 0 lo valida):** la pantalla sigue activa mientras está ampliada.

Ten en cuenta este conflicto: el lienzo debe aparecer en la captura de Discord, pero si la app captura el monitor en vivo y lo pinta en ese mismo lienzo, se captura a sí misma en bucle. Excluir el lienzo de la captura rompe el bucle, pero entonces el público no ve nada. Por eso el zoom congelado toma la imagen antes de mostrarse.

### 5.6 Presentar
- **Pizarra:** fondo oscuro, claro o translúcido, con cuadrícula opcional. Conserva sus dibujos aparte de los de la pantalla y admite varias páginas.
- **Congelar pantalla:** fija la imagen actual para anotar algo en movimiento.
- **Cuenta atrás** para pausas y ejercicios.
- **Resaltar clics y cursor**, opcional.
- **Mostrar atajos de teclado**, opcional y desactivado por defecto. Solo combinaciones con `Ctrl`, `Alt` o `Win`; nunca texto normal, que podría ser una contraseña. No guarda ni registra pulsaciones.
- **Notas privadas:** texto que solo ve quien comparte.

### 5.7 Guardar y compartir
- Copiar al portapapeles el monitor o un recorte, con las anotaciones, listo para pegar en el chat.
- Guardar como PNG y guardar o abrir sesiones editables en JSON.
- Las capturas no incluyen la barra ni las notas privadas.

### 5.8 Ventana espejo
Discord no muestra el lienzo si se comparte una sola ventana, porque son ventanas distintas. Ofrece una ventana espejo que muestra en vivo la ventana elegida con las anotaciones encima. Prueba primero con una miniatura de DWM (`DwmRegisterThumbnail`), que apenas consume; comprueba que Discord la captura, porque no está confirmado. Si no, valora `PrintWindow` con `PW_RENDERFULLCONTENT` y mide su coste. El usuario comparte el espejo en Discord y el resto del escritorio queda privado. Excluye la propia ventana espejo de la lista de ventanas elegibles. Advierte que el sonido del programa original puede no transmitirse.

## 6. Interfaz

- **Barra** compacta, arrastrable, plegable a un botón y que recuerda su posición por monitor. Solo muestra lo frecuente: modo, herramientas principales, colores, grosor, tinta temporal, deshacer, borrar y copiar. El resto va en «Más».
- **Menú radial** con clic derecho en modo dibujo: herramientas y colores alrededor del cursor. Se puede elegir con un solo gesto, pulsando, arrastrando y soltando.
- **Bandeja del sistema:** mostrar u ocultar la barra, ajustes, iniciar con Windows y salir.
- **Primer uso:** un único aviso breve con el atajo principal y «En Discord, comparte la pantalla entera o la ventana espejo».
- Interfaz en español e inglés, con los textos en una sola tabla. Tema oscuro por defecto. Se puede usar con teclado y respeta la opción de Windows de reducir animaciones.
- Diseño sobrio y propio. Nada de logos ni marcas de Discord.

### Atajos por defecto

Todos configurables. Si uno está ocupado, avisa y permite cambiarlo; la app sigue funcionando.

| Global | Acción |
|---|---|
| `Ctrl+Alt+D` | Dibujar (pulsar alterna, mantener es momentáneo) |
| `Ctrl+Alt+F` | Foco |
| `Ctrl+Alt+Z` | Zoom |
| `Ctrl+Alt+K` | Pizarra |
| `Ctrl+Alt+H` | Ocultar o mostrar anotaciones |
| `Ctrl+Alt+B` | Borrar todo |

| En modo dibujo | Acción |
|---|---|
| `1` a `6` | Lápiz, subrayador, flecha, rectángulo, números, foco |
| `O`, `N`, `X`, `E`, `V`, `L`, `C` | Elipse, línea, texto, borrador, seleccionar, láser, censura |
| `T` | Tinta temporal |
| `Ctrl+Z`, `Ctrl+Y` | Deshacer, rehacer |
| `Ctrl+C`, `Ctrl+Mayús+C` | Copiar monitor, copiar recorte |
| `Supr` | Eliminar la selección; sin selección, borrar todo |
| Rueda | Grosor, tamaño del foco o zoom |
| `Esc` | Cerrar lo que esté abierto; si no hay nada, volver al ratón |

Mientras se escribe texto, las letras escriben y no cambian de herramienta. En el teclado español `AltGr` equivale a `Ctrl+Alt`: no uses como atajo global combinaciones que produzcan caracteres, como `Ctrl+Alt+E` (€) o `Ctrl+Alt+2` (@).

`RegisterHotKey` no avisa al soltar la tecla. Para el dibujo momentáneo, detecta la pulsación con `RegisterHotKey` y consulta después el estado de la tecla hasta que se suelte. No instales un gancho global de teclado solo para eso.

## 7. Rendimiento y fiabilidad

Son objetivos que hay que medir, no suponer:
- En reposo, cero fotogramas pintados, CPU cercana a 0 % y ningún temporizador activo.
- Ejecutable de menos de 2 MB y menos de 60 MB de memoria privada en reposo.
- Sin anotaciones y en modo ratón, oculta el lienzo y libera sus texturas.
- Solo se crea lienzo en el monitor donde se dibuja.
- Pinta cuando hay cambios, nunca en un bucle continuo. Las animaciones usan un reloj que se detiene al acabar.
- En portátiles con dos gráficas, dibuja con la de bajo consumo si es posible. La captura debe usar la gráfica conectada a ese monitor.
- Trazo fluido a la frecuencia del monitor en 2560×1600, con 500 trazos en pantalla.
- Los trazos terminados se guardan en una textura; cada fotograma solo pinta lo que cambia.
- Usa los puntos intermedios del ratón o lápiz que Windows agrupa, para no perder detalle en movimientos rápidos.
- Arranque en menos de 0,5 s.

Debe recuperarse sin cerrarse de: pérdida del dispositivo gráfico, suspensión, bloqueo de sesión, conectar o quitar monitores y cambios de resolución o escalado. Una sola instancia. Si la app falla, el lienzo no puede quedarse bloqueando los clics.

Privacidad: sin red. Las capturas viven solo en memoria, salvo que el usuario las guarde. Los registros no contienen textos, imágenes ni títulos de ventanas.

## 8. Fases

### Fase 0. Validar lo arriesgado
Haz un prototipo mínimo y desechable en `spikes/` que responda con pruebas:
1. ¿Se ve el lienzo transparente con DirectComposition sobre otros programas?
2. ¿Los clics llegan a otro proceso al alternar los estilos, sin parpadeo?
3. Al capturar el monitor con Desktop Duplication, ¿aparece el trazo y no la barra? Prueba también con una ventana transparente pequeña, para el menú radial.
4. ¿Se ve en la captura el zoom de `MagSetFullscreenTransform`? Microsoft ya no recomienda esa API, así que trátala como dudosa. Si no se ve o falla, descarta el zoom en vivo.

5. ¿Cuánta memoria, CPU y GPU gasta en reposo y al dibujar?

Después **para y pídeme que lo pruebe en una llamada real de Discord**, con una lista corta de lo que debo mirar. Anota los resultados en `DECISIONES.md`.

**Salida:** 1, 2 y 3 confirmados también en Discord. Si algo falla, propón una alternativa antes de seguir.

### Fase 1. Lo esencial
Modos, multimonitor, atajos globales, lápiz, subrayador, flecha, rectángulo, borde de contraste, tinta temporal, deshacer y rehacer, borrar, barra y bandeja.
**Salida:** se puede usar en una clase real. Párate para que la pruebe.

### Fase 2. Explicar mejor
Números, foco, láser, texto, elipse, línea, borrador, selección, censura, `Mayús`, forma inteligente, menú radial y copiar.

### Fase 3. Presentar
Zoom congelado, pizarra con páginas, congelar pantalla, cuenta atrás, notas privadas, vista del espectador y guardar sesiones. Zoom en vivo solo si se validó.

### Fase 4. Ventana espejo y extras
Ventana espejo, resaltar clics, mostrar atajos, presión del lápiz y ajustes completos.

### Fase 5. Entrega
Medir los objetivos del punto 7, un único `Pizarra.exe` portátil que se abre con doble clic y un `README.md` breve con uso y atajos. Sin firma digital, Windows puede mostrar un aviso al abrirlo: explícalo en el README.

## 9. Forma de trabajar

- Crea un `CLAUDE.md` breve con los comandos de compilar, probar y ejecutar, la estructura y las reglas de este documento que haya que recordar siempre.
- Antes de cada fase, enséñame un plan corto. Haz commits pequeños en local; no subas nada a un repositorio remoto sin pedírmelo.
- Decide tú los detalles menores y anótalos en `DECISIONES.md`. Pregúntame solo si cambia lo que verá el usuario o es difícil de deshacer.
- Escribe pruebas para la lógica de `core`: geometría, formas inteligentes, deshacer, numeración, tiempos de la tinta (con reloj simulado) y guardado.
- Escribe pruebas de integración que dibujen, capturen el monitor y comprueben píxeles: el trazo aparece, la barra no y la censura tapa por completo.
- Abre la app y comprueba el resultado con capturas. Que compile no significa que funcione.
- Al cerrar una fase, di qué has probado, qué no has podido probar y qué debo mirar yo. No des por hecho nada que no hayas ejecutado.
- Si una función compromete la fluidez o la sencillez, dilo y propón recortarla.

## 10. Terminado significa

1. Pulso el atajo, dibujo sobre VS Code, vuelvo a pulsarlo y sigo escribiendo sin tocar el ratón.
2. En Discord se ven los trazos, pero no la barra, el menú radial ni las notas privadas.
3. Funciona en dos monitores con escalados distintos, y dibujar en uno no bloquea el otro.
4. Una flecha con el grosor por defecto se distingue en un directo a 720p, sobre fondo claro y oscuro.
5. La censura no deja ver el contenido en ningún fotograma mientras esté puesta.
6. Compartir la ventana espejo muestra las anotaciones sin enseñar el resto del escritorio.
7. Todas las pruebas pasan y los objetivos de rendimiento están medidos y anotados.

Empieza comprobando que el entorno es Windows nativo (no WSL) y que hay Python con `pip`. Instala el compilador como indica el punto 3, compila una ventana mínima para confirmarlo y enséñame el plan de la fase 0.
