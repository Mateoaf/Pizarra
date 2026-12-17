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

## Fase 2 (2026-12-17)

- **Capas del lienzo, de abajo arriba:** anotaciones (fijas, temporal y en curso, dentro de un grupo que apaga «Ocultar anotaciones»), censura, foco y láser. La censura queda por encima de todo lo que se dibuja y fuera del grupo que se oculta.
- **Historial genérico:** cada acción guarda lo quitado y lo añadido. Mover, cambiar el tamaño, cambiar el color, duplicar, borrar con el borrador, editar un texto y la forma inteligente son una sola acción cada uno (`Preview` + `RecordModify`, `MergeLast`).
- **Números:** contador por monitor; cada número nuevo toma el menor libre, así que rellena los huecos al borrar. Un clic lo pone; arrastrar le añade una flecha desde el círculo.
- **Mayús:** ángulos de 45° en lápiz, subrayador, línea, flecha y flecha de los números (conserva el largo); cuadrado o círculo en rectángulo, elipse y censura. Con Mayús no salta la forma inteligente.
- **Forma inteligente:** solo con el lápiz. Si el cursor se queda quieto (menos de 3 px) medio segundo sin soltar, el trazo se convierte en línea, flecha, rectángulo o elipse, y queda fijo hasta soltar. Se guarda primero el trazo a mano y luego se sustituye: `Ctrl+Z` devuelve el original.
- **Borrador (`E`):** quita trazos enteros al tocarlos, con un radio de `max(8 px, 1,5 × grosor)`. Un arrastre se deshace de una vez. **No borra censuras**: solo se quitan seleccionándolas y pulsando `Supr`, o con «Borrar todo» confirmado.
- **Selección (`V`):** clic sobre un trazo o recuadro arrastrando. Se mueve arrastrando y se escala por las esquinas. Un color de la barra o del menú radial cambia el de lo seleccionado. `Ctrl+D` duplica y `Supr` borra (también censuras). El marco de la selección se pinta en la capa del trazo en curso: **lo ven quienes miran**, para que sigan lo que se mueve.
- **Texto (`X`):** un clic pone el cursor y un clic sobre un texto lo edita. Varias líneas con `Intro`, flechas, `Inicio`/`Fin`, borrar por palabras con `Ctrl`, y `Ctrl+V` pega texto. Termina con `Esc`, `Ctrl+Intro` o un clic fuera; un texto vacío no se guarda. Mientras se escribe, las letras no cambian de herramienta. El tamaño sale del grosor (`10 + 2,5 × grosor` px a 720p). Letra Segoe UI seminegrita o Consolas negrita («Más»), con borde de contraste o con fondo («Más»).
- **Censura (`C`):** gris muy oscuro `#232427` con rayas diagonales sutiles `#2D2F33` (6 px cada 18 px, ancladas al monitor), opaca y ajustada a píxeles enteros para no dejar bordes translúcidos. Nunca es tinta temporal y no le afecta «Ocultar anotaciones». «Borrar todo» quita lo demás y pregunta en un aviso privado «Quedan N censuras. ¿Quitarlas también?»; quitarlas es otra acción que se puede deshacer.
- **Censura y pérdida del dispositivo:** al reconstruir los gráficos, los lienzos viejos siguen en pantalla hasta que se ven los nuevos. La prueba fuerza la reconstrucción y vigila cada fotograma sin ver fugas. **Límites que quedan:** si el dispositivo se pierde de verdad (controlador que se reinicia), su contenido puede desaparecer antes de que la app se entere, unos fotogramas. Si la app falla, el filtro de excepciones oculta los lienzos, censura incluida: no tapar la pantalla para siempre pesa más.
- **Foco (`6` o `Ctrl+Alt+F`):** oscurece al 62 % todo salvo un círculo (por defecto) o un rectángulo de proporción 1,6:1 («Más», o `6` otra vez con el foco puesto). La rueda cambia el tamaño (80 a 600 px a 720p, por defecto 240). Sigue al cursor también en modo ratón, sin tapar los clics, gracias a la entrada en bruto del ratón (`RIDEV_INPUTSINK`), que solo se registra mientras el foco está puesto y nunca incluye el teclado. Solo aparece en el monitor del cursor. Lo ven quienes miran. `Esc` lo quita antes de salir del modo dibujo.
- **Láser (`L`):** estela de 0,35 s que sigue al cursor sin pulsar; el cursor se oculta sobre el lienzo y la punta hace de puntero mientras esté encima.
- **Ritmo de pintado del láser y del foco:** un temporizador de un disparo de 15 ms, solo mientras se mueven. `DwmFlush` devolvía al instante en esta máquina y el bucle llenaba la cola de mensajes.
- **Menú radial:** clic derecho en modo dibujo. 12 herramientas fuera y 6 colores dentro, sobre el cursor (desplazado si no cabe junto a un borde). Se elige pulsando, arrastrando y soltando; soltar en el centro lo deja abierto para elegir con un clic, y soltar fuera lo cierra. Es privado.
- **Barra:** se añade «Copiar». «Más» lleva arriba una fila con las 9 herramientas que no caben en la barra (números, foco, elipse, línea, texto, borrador, seleccionar, láser y censura) y debajo las opciones. El botón «Más» muestra la herramienta extra elegida. Las casillas dejan el menú abierto.
- **Copiar (`Ctrl+C` el monitor, `Ctrl+Mayús+C` un recorte):** con GDI (`BitBlt` con `CAPTUREBLT`) y no con Desktop Duplication, como decía la especificación. Así no se crea un segundo dispositivo gráfico (unos 20 MB) y GDI también deja fuera las ventanas privadas e incluye el lienzo; la prueba lo comprueba con píxeles. El recorte se marca con un marco privado que no recibe clics. La selección y el texto a medio escribir no salen en la copia.
- **Formatos del portapapeles:** PNG al momento (unos 0,5 MB) y mapa de bits de 24 bits por representación diferida (solo se hace si un programa lo pide). Windows guarda los datos del portapapeles en la memoria de quien copia: con el historial del portapapeles activado, el mapa de bits se pide al instante y ocupa unos 7 MB a 1920×1200 hasta que se copia otra cosa.
- **Geometrías guardadas:** se rehacen si cambia la forma del trazo (huella de puntos, grosor, texto…), para que mover o editar no muestre la forma vieja.
- **Último punto:** con movimientos rápidos, el punto final llega solo con el evento de soltar; ahora se añade al trazo.
- **Registro de fallos:** guarda el código y la dirección relativa al ejecutable, sin nada del usuario.
- **Pruebas:** `build.py test` suma 257 comprobaciones del núcleo y 87 de integración. Entre las de integración: la censura vigilada fotograma a fotograma, menú radial, aviso y marco de recorte fuera de la captura (con control), foco con el ratón de verdad, copiar y los píxeles de cada herramienta. La prueba del foco mueve el ratón (sin clics) y lo devuelve a su sitio; la de copiar guarda y repone el texto del portapapeles. `tests\entrada_real.ps1` suma menú radial, `Mayús`, forma inteligente, texto, borrador, foco en modo ratón con un clic que atraviesa y copiar, y repone los ajustes y el portapapeles del usuario.
- **Medidas (Intel, 1920×1200 al 125 %):** exe de 464 KB. 44,3 MB al arrancar y 46,3 MB en reposo tras usar todas las herramientas y el foco. Tras copiar, 57,8 MB mientras la copia está en el portapapeles. 0 ms de CPU en 3 s de reposo; ni pintados, ni temporizadores, ni entrada en bruto en reposo.

**Aprobado por el usuario tras probarla en Discord:** copiar con GDI, la memoria del portapapeles tras copiar y el marco de selección visible para quienes miran.

## Fase 3 (2026-12-17)

- **Zoom en vivo (`MagSetFullscreenTransform`) descartado** a petición del usuario: solo hay zoom congelado.
- **Espacios con historial propio:** pantalla, pizarra (todas sus páginas en un historial) e imagen congelada. Deshacer en uno no toca los otros. Si se deshace algo de otra página de la pizarra, la pizarra pasa a esa página para que se vea.
- **Zoom congelado (`Ctrl+Alt+Z`, «Más»):** antes de enseñar nada se toma una imagen del monitor con GDI (`BitBlt` con `CAPTUREBLT`). Lleva las anotaciones y no lleva las ventanas privadas. Las censuras se queman opacas en los píxeles, con un píxel de margen, y encima van sus rayas, que se amplían con la imagen. La imagen se sube una vez a una superficie de DirectComposition y el zoom es una transformación de DWM: ampliar o recorrer la imagen no repinta nada. Entra animado a 2× en 0,2 s y sale en 0,16 s; sin animación si Windows pide reducir el movimiento.
- **Zoom: control.** La rueda amplía de 1,25 en 1,25 entre 1× y 4×, manteniendo el punto bajo el cursor. `Ctrl+rueda` cambia el grosor (petición del usuario). Sin pulsar, la vista sigue al cursor sin saltos: el desajuste se reparte hacia el borde al que va el cursor, de modo que con él en el borde se ve el borde de la imagen. Al pulsar, la vista se queda quieta y se dibuja sobre la imagen. Los trazos se guardan en coordenadas de la imagen, con el grosor dividido por el zoom: se ven nítidos y del grosor elegido. `Esc` sale y lo dibujado se descarta.
- **Congelar (`P` en modo dibujo, «Más»):** la misma imagen a 1×, sin seguir al cursor. La rueda es el grosor. Pasar de congelar a zoom reutiliza la imagen. Es para dibujar sobre algo que se mueve (un vídeo, una animación).
- **Abrir el zoom, congelar o la pizarra desde el modo ratón** entra en modo dibujo. Al salir del espacio se vuelve al ratón. Salir del modo dibujo cierra el espacio. Si se pierde el dispositivo o cambian los monitores, la imagen congelada se descarta. La pizarra se vuelve a abrir tras reconstruir los gráficos.
- **Memoria del zoom:** la imagen sube a la gráfica por franjas de 64 filas, a través de una textura intermedia pequeña que se reutiliza y se suelta. Con `UpdateSubresource` de la imagen entera, el controlador de Intel se quedaba un búfer de unos 13 MB tras el primer zoom, que no devolvían ni `Trim` ni rehacer el dispositivo. Ahora abrir el zoom no suma memoria privada a 1920×1200 (la superficie vive en la memoria de la gráfica) y salir no deja nada. Las superficies del espacio salen de una fábrica propia, que se suelta al salir. Al salir también se piden de vuelta las cachés de Direct2D y del controlador.
- **Pizarra (`Ctrl+Alt+K`, «Más»):** fondo oscuro `#1C1E21` (por defecto), claro `#F4F4EF` o translúcido (`#141518` al 75 %), con cuadrícula opcional de 40 px a 720p. Fondo y cuadrícula son superficies de 1×1 píxel estiradas, así que casi no gastan memoria. `AvPág` pasa a la página siguiente y crea una nueva tras la última, pero solo si la última tiene algo. `RePág` vuelve. Un aviso privado dice la página. Las anotaciones de la pantalla no se ven en la pizarra. Su censura queda debajo: una pizarra opaca la tapa y una translúcida la deja tapando.
- **«Borrar todo» en la pizarra** limpia solo la página actual, sin tocar las demás páginas ni la pantalla (petición del usuario). Se puede deshacer.
- **Cuenta atrás («Más»: 1, 3, 5, 10 o los minutos de `cuenta_atras_minutos`, 15 por defecto):** cifras blancas monoespaciadas con borde de contraste, en la esquina de arriba a la derecha, que **ven quienes miran**. Se repinta solo cuando cambia la cifra, con un temporizador de un disparo hasta el siguiente cambio. Al llegar a 0 se pone amarilla, DWM la hace parpadear 2,4 s y desaparece. Sin sonido. Un clic sobre ella o `Esc` la paran; en «Más» se convierte en «Parar».
- **Notas privadas (`Ctrl+Alt+N`):** ventana propia excluida de la captura; si la exclusión falla, no se abre. Tema oscuro y cuadro de texto estándar. El atajo alterna entre escribir (recibe teclado y clics) y leer: translúcida, los clics la atraviesan y el foco vuelve a la ventana anterior. Se guarda en `%APPDATA%\Pizarra\notas.txt` un segundo después de dejar de teclear, al pasar a leer y al cerrar. Su contenido nunca se registra. Recuerda su posición y tamaño (`notas_ventana`).
- **Vista del espectador («Más»: «Vista a 720p»):** ventana privada que enseña el monitor reducido a 720p con su forma (1152×720 en 16:10), unas diez veces por segundo. Va en otro monitor si lo hay; si no, en una esquina al 45 %. No se activa al hacer clic; un clic cambia de monitor. **Cambio sobre el plan:** en vez de `StretchBlt` desde la pantalla usa Desktop Duplication y reduce en la CPU (bilineal hasta la mitad, media por bloques por debajo). Leer la pantalla con GDI costaba 24–36 ms por imagen, unos 20 % de un núcleo sin parar. Con la duplicación, con la pantalla quieta no hace nada (0 ms en 2 s) y con la pantalla cambiando sin parar gasta en torno al 11 %. Descarta los cambios que caen dentro de su propia ventana, que si no se realimentaría. Si no puede duplicar la pantalla (monitor girado, o la duplicación ocupada en el mismo proceso), usa GDI. No enseña el puntero, igual que la captura de las pruebas.
- **Sesiones (`Ctrl+S` guardar, `Ctrl+O` abrir, «Más»):** JSON legible propio (`"formato": "pizarra-sesion"`, versión 1) con los monitores (nombre y tamaño), las anotaciones de la pantalla y todas las páginas de la pizarra; la tinta temporal no se guarda. Se usan los cuadros estándar de Windows, con un nombre propuesto «Pizarra AAAA-MM-DD HH.MM». Al abrir, cada monitor guardado se busca por nombre, luego por posición y si no, el primero. Los trazos se escalan si cambia el tamaño. Abrir sustituye las anotaciones (no las censuras actuales) y se deshace de una vez. Un archivo dañado o de otro formato se rechaza sin tocar nada; un trazo raro se salta y se avisa cuántos. Hay límites (64 MB, 100 000 trazos, 200 000 puntos por trazo) para no colgarse con un archivo malicioso.
- **PNG (`Ctrl+Mayús+S`, «Más»):** guarda el monitor del cursor como lo vería quien mira, con la misma captura que copiar.
- **«Más»:** filas de botones para zoom, congelar y pizarra; fondo de la pizarra y cuadrícula; cuenta atrás; notas y vista; guardar, abrir y PNG. Al pasar el ratón, el pie del menú explica la opción con su atajo (solo combinaciones con Ctrl, Alt o Win). Fondo y cuadrícula dejan el menú abierto.
- **Error arreglado de la fase 2:** desde «Salir», la tabla de textos estaba desplazada una posición respecto a sus identificadores. La pregunta de la censura, por ejemplo, decía «Mostrar la barra». Ahora cada texto lleva su identificador y la compilación comprueba el orden.
- **Pruebas:** `build.py test` suma 385 comprobaciones del núcleo (páginas, vista del zoom, reloj, JSON y sesiones) y 161 de integración. Entre las de integración:
  - zoom con las marcas al doble de distancia, la imagen que no cambia aunque cambie el fondo, dibujar, la rueda y `Ctrl+rueda`;
  - zoom y congelar sobre una censura, vigilados fotograma a fotograma;
  - pizarra: fondo, cuadrícula, páginas, «Borrar todo» por página y la translúcida con censura;
  - cuenta atrás;
  - notas y vista fuera de la captura, con control;
  - sesión guardada y abierta con los mismos píxeles, archivo dañado y PNG;
  - el menú «Más» fuera de la captura, con control. Deja una imagen en `build\menu_mas.png` para revisarlo a ojo.

  Antes de empezar, la prueba espera 5 s sin uso, porque algunas pruebas mueven el ratón de verdad. Si alguien lo mueve a mitad de la prueba, fallan las del láser, el foco y el zoom. `tests\entrada_real.ps1` añade el zoom con la rueda y `Ctrl+rueda`, congelar, las páginas de la pizarra y escribir en las notas, y repone las notas del usuario.
- **Medidas (Intel, 1920×1200 al 125 %):**
  - exe de 598 KB;
  - en reposo tras usarlo todo, 53,3 MB, con el portapapeles ya en otra cosa;
  - 60,9 MB mientras la copia de la pantalla sigue en el portapapeles;
  - abrir el zoom, 1,4 MB;
  - 0 ms de CPU en 3 s de reposo, sin pintados ni temporizadores.

**Fase 3 aprobada por el usuario** tras probarla en Discord.

## Láser en modo ratón (2026-12-17)

- **Problema:** el láser era solo una herramienta del modo dibujo, en el que el lienzo se queda con los clics. Mientras se señalaba no se podía hacer clic ni desplazarse con la rueda en lo que se enseñaba.
- **`Ctrl+Alt+L` (`atajo_laser`, y una casilla en «Más»):** enciende y apaga un láser que sigue al cursor sin entrar en modo dibujo. El lienzo sigue dejando pasar clics, rueda y teclado.
- **Cómo sigue al cursor:** con la misma entrada en bruto del ratón que el foco (`RIDEV_INPUTSINK`). Está registrada solo mientras el foco o este láser están puestos, y nunca incluye el teclado. Cada mensaje de movimiento añade un punto, solo si el cursor ha cambiado de píxel, y el pintado va al ritmo de siempre (15 ms).
- **Qué se ve:** la flecha del ratón se sigue viendo junto a la punta. Con el ratón quieto, la estela se apaga y queda la punta, sin pintados ni temporizadores.
- **La `L` del modo dibujo no cambia.** Donde se dibuja con la herramienta láser, la estela la pinta el lienzo, para no duplicar puntos.
- **Pruebas:** 166 de integración y 43 de entrada real.
  - Con el ratón de verdad: la estela sigue al cursor y los clics llegan a la ventana de debajo.
  - Quieto, no se pinta nada.
  - Al apagarlo no quedan láser, lienzo ni entrada en bruto.
  - En reposo tras usarlo todo, 53,5 MB.
- **Pendiente visto de paso:** la app ignora `WM_CLOSE` en su ventana oculta, así que `taskkill` sin `/F` no la cierra.

## Fase 4, paso 1: ventana espejo (2026-12-17)

- **Para qué:** compartir en Discord una sola ventana con las anotaciones encima. Discord, al compartir una ventana, no ve el lienzo, que es otra ventana.
- **Cómo se abre:** en «Más», «Espejo».
  - Entra en modo dibujo y el siguiente clic elige la ventana. Ese clic no le llega a ella.
  - Un marco privado enseña cuál se va a elegir. `Esc` cancela.
  - Se saltan las ventanas de Pizarra, las del escritorio y la barra de tareas, y las ocultas o minimizadas.
- **La ventana espejo** es normal y se llama «Pizarra · espejo».
  - Nunca lleva el título de la otra ventana, y el registro tampoco.
  - No se excluye de la captura, porque es lo que se comparte.
  - Se abre a 1:1 en otro monitor si lo hay; si no, a la mitad en una esquina.
  - Si se cambia su tamaño, la ventana reflejada se encaja con bandas gris oscuro.
- **Dos miniaturas de DWM, una encima de otra:**
  - debajo, la de la ventana reflejada (`DwmRegisterThumbnail`);
  - encima, la del lienzo de su monitor, recortada al marco de esa ventana y a la misma escala.
  - No se copia ni se repinta nada: el espejo añade unos 0,1 MB.
  - Se ve lo mismo que en la pantalla: censura, tinta temporal, láser y foco.
- **Por qué no visuales propios con las mismas superficies, como estaba en el plan:**
  - Se probaron, y las anotaciones no se veían. DWM dibuja la miniatura encima de todo lo de la ventana destino, incluido su árbol de DirectComposition.
  - La miniatura del lienzo reutiliza igualmente lo ya pintado, y sale encima porque se registra después.
- **Sigue a la ventana sin sondear,** con `SetWinEventHook` limitado a su proceso e hilo:
  - si se mueve o cambia de tamaño, se recoloca;
  - si se minimiza, sale un mensaje en el espejo y nada de la ventana;
  - si se cierra, se cierra el espejo con un aviso.
- **Mientras haya espejo** el lienzo de ese monitor no se destruye, aunque no tenga anotaciones. Si los gráficos o los monitores se rehacen, la miniatura del lienzo se vuelve a enlazar.
- **Aviso al abrir:** dice qué ventana compartir en Discord y que el sonido del programa puede no transmitirse.
- **Arreglo de paso:** al destruir un panel se olvidan sus temporizadores. Antes, un aviso que estaba en pantalla al rehacer los gráficos dejaba un temporizador fantasma en la cuenta.
- **Pruebas:** 179 de integración y 43 de entrada real.
  - El espejo enseña la ventana y el trazo encima.
  - La censura tapa el secreto en el espejo en todos los fotogramas mientras se cambia su tamaño.
  - El espejo sigue a la ventana cuando se mueve.
  - Con la ventana minimizada no la enseña; al volver, sí.
  - Tras rehacer los gráficos no hay fugas.
  - Al cerrar la ventana reflejada se cierra el espejo, sin temporizadores ni lienzo.
  - `PrintWindow(PW_RENDERFULLCONTENT)` del espejo también ve la ventana y las anotaciones.

**Paso 1 confirmado por el usuario en una llamada real de Discord:** la ventana espejo se ve bien con las miniaturas de DWM. No hace falta `PrintWindow`.

## Fase 4, paso 2: resaltar clics y cursor (2026-12-17)

- **«Más» → «Enseñar: Clics / Cursor».** Ajustes `resaltar_clics` y `halo_cursor`. Los dos vienen apagados.
- **Clics:** en cada clic en modo ratón sale un aro que crece y se apaga en medio segundo.
  - Ámbar el izquierdo (y el central), azul el derecho. Lleva un borde oscuro para verse sobre fondos claros.
  - Lo anima DWM (escala y opacidad), sin temporizadores ni pintados.
  - Hay seis visuales que se reutilizan por turnos. Al acabar la animación quedan transparentes, sin coste.
- **Cursor:** un halo amarillo suave alrededor del cursor en modo ratón.
  - Se pinta una vez y solo se mueve. Los movimientos se agrupan como los del foco.
- **Cuándo no salen:**
  - En modo dibujo no hay aros ni halo, porque los clics dibujan y el cursor ya enseña el grosor.
  - No hay aro sobre las ventanas que no ven los demás (barra, ajustes...: las de `WDA_EXCLUDEFROMCAPTURE`).
  - En la ventana espejo salen igual que en la pantalla, porque son parte del lienzo.
- **Entrada:** la misma entrada en bruto del ratón que el foco y el láser, registrada solo mientras una de estas opciones está puesta. De cada mensaje solo se leen los botones.
- **Mientras están puestos** se mantiene el lienzo del monitor del último aro y el del halo, aunque no tengan anotaciones.
- **Pruebas:** con clics de verdad (`SendInput`):
  - el aro ámbar y el azul salen donde se hace clic;
  - se apagan solos sin temporizadores ni pintados;
  - en modo dibujo no salen;
  - el halo sigue al cursor, se va en modo dibujo y vuelve al salir;
  - al apagarlo todo no quedan lienzo ni entrada en bruto.
- **Arreglo en las pruebas:** con Discord abierto, Windows pintaba el cursor por software y salía en las capturas, justo en los píxeles medidos bajo el cursor (foco, láser, pizarra). En la prueba, el lienzo y las ventanas de prueba usan ahora un cursor transparente.

## Fase 4, paso 3: mostrar atajos (2026-12-17)

- **«Más» → «Enseñar: Atajos».** Ajuste `mostrar_atajos`, apagado por defecto.
- **Qué se enseña:** solo combinaciones con `Ctrl`, `Alt` o `Win`, en una burbuja abajo en el centro («Ctrl + Mayús + S»).
  - Se ve 1,2 s y se apaga en 0,3 s. Lo hace DWM, sin temporizadores. Con «reducir animaciones», 1,5 s y sin fundido.
  - La burbuja va en una capa del lienzo, así que la ven los demás.
  - Si hay ventana espejo, sale dentro de la ventana reflejada, porque es lo que se comparte. Si no, en el monitor de la ventana activa.
- **Qué no se enseña nunca:**
  - letras, números o teclas solas;
  - `Mayús` + tecla;
  - lo que se escribe con `AltGr` (Alt derecho, que en el teclado español es `Ctrl+Alt`: @, €, #...);
  - los modificadores solos;
  - las teclas sin nombre conocido.
  - La decisión y el texto están en `core/keys.cpp`, con pruebas propias.
- **Privacidad:**
  - El teclado se registra (entrada en bruto, sin `RIDEV_NOLEGACY`) solo mientras la opción está puesta.
  - Cada pulsación se decide al llegar y se olvida. Solo se recuerdan:
    - qué modificadores están pulsados;
    - la tecla de la última combinación enseñada, para no repetirla al mantenerla.
  - Nada se guarda, se cuenta ni va al registro.
- **Modificadores:** se siguen con la propia entrada en bruto, no con `GetAsyncKeyState`. Al procesar el mensaje, el estado del teclado puede ir ya por delante (escribiendo rápido, o con entrada inyectada) y la combinación se perdería.
- **Pruebas:**
  - **Núcleo:** 20 casos del filtro (combinaciones, nombres en español e inglés, AltGr, letras, Mayús y modificadores).
  - **Integración:** con teclas de verdad (`SendInput`), enviadas solo cuando el lienzo es la ventana activa, para que nunca lleguen a otro programa.
    - `Ctrl+Mayús+K` enseña la burbuja y se apaga sola sin temporizadores.
    - `J`, `Mayús+J`, `AltGr+J` y `Ctrl` solo no enseñan nada.
    - Al apagarlo no quedan teclado ni lienzo.
  - **En reposo:** no se escucha el teclado.
  - `build\atajo.png` guarda la burbuja para revisarla a ojo.

## Fase 4, paso 4: presión del lápiz (2026-12-17)

- **Qué hace:** con un lápiz digital, el lápiz (la herramienta) cambia de grosor según lo que se aprieta.
  - Grosor: 0,4 sin apretar, 1 a media presión y 1,6 apretando del todo.
  - Con ratón o dedo no hay presión y todo sigue igual.
  - Solo afecta al lápiz. El subrayador, las flechas y las formas son de grosor fijo.
- **Entrada:** el lienzo lee la presión de cada punto con `GetPointerPenInfo` (y su historial, en el mismo orden que los puntos) solo si el puntero es un lápiz.
  - Los puntos que se aceptan guardan su presión, una por punto.
  - Una recta con Mayús y las formas inteligentes no llevan presión.
  - El trazo original que se recupera con Ctrl+Z sí la conserva.
- **Dibujo:** el núcleo (`core/pressure.cpp`) calcula el contorno cerrado del trazo:
  - sigue la misma curva suave que el trazo normal;
  - la presión se suaviza con los vecinos, porque el lápiz tiembla;
  - los extremos son redondos.
  - Se rellena como la punta de una flecha, así que el borde de contraste funciona sin cambios.
  - `StrokeBounds` cuenta con el grosor máximo.
- **Sesiones:** campo opcional `presion`, una por punto de 0 a 1, solo en trazos de lápiz con presión. Si no cuadra con los puntos, se descarta y el trazo queda de grosor fijo. Las sesiones sin lápiz no cambian.
- **Pruebas:**
  - **Núcleo:** factor de grosor, contorno estrecho al principio y ancho al final, un punto, presión que no cuadra, subrayador sin presión, y sesiones (se guarda, se lee, se descarta si no cuadra).
  - **Integración:** un trazo apretando cada vez más da 8 px al principio y 14 al final; el mismo sin presión, 12 y 12.
- **No probado con un lápiz de verdad.** `InjectSyntheticPointerInput` con un lápiz sintético no entrega ningún mensaje a las ventanas en esta máquina (con o sin ventana destino, marcos, tiempos o `EnableMouseInPointer`). El toque sintético sí llega.
  - Por eso la prueba de integración mete la presión por la misma puerta que usa el lienzo (`PointerDown` y `PointerMove` con presión).
  - Leer la presión de los mensajes `WM_POINTER` de un lápiz real queda para probar a mano.
- **Pruebas más robustas:** las secciones nuevas ya no entran en modo dibujo con `ToggleDraw` (el monitor del cursor), sino en el monitor de la prueba. Con el cursor en otro monitor, elegir la ventana del espejo fallaba y arrastraba al resto.

## Fase 4, paso 5: ventana de ajustes

- **Qué es:** un `Panel` más (privado con `WDA_EXCLUDEFROMCAPTURE` comprobado, Direct2D, siempre encima). Se abre desde la bandeja y desde «Más» → «Ajustes…». Se arrastra por el título y se cierra con la X, «Cerrar» o Esc.
  - Una sola función, `Layout`, da los rectángulos de todo; el pintado y los clics salen de ella, así no se descuadran.
- **Qué cambia:** idioma, iniciar con Windows, los ocho atajos, los seis colores de la paleta, el grosor, la espera y el fundido de la tinta temporal, los minutos de la cuenta atrás propia y siete opciones (clics, halo, atajos, foco rectangular, texto monoespaciado, texto con fondo, esquinas). Todo se aplica al momento y se guarda en `ajustes.txt`; el archivo sigue sirviendo, y desde la ventana hay un enlace para abrirlo.
- **Paleta:** 6 colores cambiables, en `colores=#RRGGBB,...`. Se cambian eligiendo un color de la paleta y luego uno de 18 propuestos, todos vivos y legibles con el borde de contraste. Sin selector libre de color: se evita elegir colores ilegibles a 720p y se ahorra un diálogo.
- **Atajos:**
  - Para capturar una combinación, la ventana toma el teclado un momento: se le quita `WS_EX_NOACTIVATE` tras un clic en ella. Al acabar, el foco vuelve a la ventana anterior.
  - Mientras se captura, los atajos globales se sueltan, porque si no la combinación saltaría en vez de llegar.
  - Se rechazan:
    - lo que no lleva Ctrl, Alt o Win;
    - lo que ya es de otro atajo de Pizarra (dice de cuál);
    - Ctrl+Alt+tecla cuando en el teclado actual escribe un carácter, porque es AltGr (con el teclado español, Ctrl+Alt+E escribe €). Se comprueba con `ToUnicodeEx` sin cambiar el estado del teclado;
    - lo que otro programa tiene registrado: queda marcado «ocupado» y el atajo anterior sigue funcionando.
  - En la lista, un atajo que no se pudo registrar al arrancar sale en rojo con «ocupado».
- **«Iniciar con Windows» en la prueba:** se guarda en memoria y no toca el registro del usuario. `SaveSettings` en la prueba actualiza los valores en memoria sin escribir archivo, para poder comprobar qué se guardaría.
- **Pruebas:**
  - excluida de la captura, más el control sin exclusión;
  - abrir no roba el foco;
  - opciones, idioma, paleta, grosor, tinta, cuenta atrás e inicio;
  - atajo nuevo registrado de verdad, con el viejo liberado;
  - repetido, ocupado por otra ventana, sin modificador, Esc y AltGr con teclado español;
  - se cierra.
  - La prueba guarda una imagen en `build\ajustes.png`.
- **Captura de la prueba más segura:** `DesktopCapture::Px` devuelve 0 fuera de rango. Si Windows quita la duplicación y el monitor no vuelve, la prueba falla en vez de reventar. Pasó una vez, en la sección 28, con un cambio de pantalla ajeno a la prueba.

## Fase 4, paso 6: cerrar bien desde fuera

- **El fallo:** `taskkill` sin `/F`, o cualquiera que mandase `WM_CLOSE`, llegaba a `DefWindowProc`:
  - la ventana principal se destruía sin `PostQuitMessage`, y el proceso seguía vivo sin bandeja ni atajos;
  - a un lienzo o a un panel, los destruía por debajo de la app.
- **Ahora:**
  - la principal trata `WM_CLOSE` como «Salir»: guarda las notas y los ajustes, quita el icono, suelta los atajos y libera los gráficos;
  - lienzos y paneles pasan su `WM_CLOSE` a la principal y no se destruyen;
  - las ventanas que el usuario cierra con su X (notas, espectador, espejo) siguen cerrándose solas;
  - en los ajustes, Alt+F4 (`SC_CLOSE`) cierra solo los ajustes, y Alt+F4 no se acepta como atajo.
- **Pruebas:** en la integración, `WM_CLOSE` a un lienzo y a la barra (siguen vivos y avisan a la principal) y Alt+F4 en los ajustes. En `entrada_real.ps1`, `taskkill /PID` sin `/F` cierra la app real con código 0 y «Pizarra termina» en el registro.

## Fase 5: prueba de estrés con 500 trazos

- **Prueba nueva (integración, sección 32):**
  - Pone 500 trazos que cubren todo el monitor: lápiz, subrayador, flechas, rectángulos y elipses, 38 719 puntos.
  - Dibuja un trazo en curso de 2 s que cruza la pantalla y otro corto, de 1 s.
  - Mide el trabajo de cada pintado y los pintados por segundo, y lo compara con la pantalla vacía.
- **Hallazgo 1: `DwmFlush` no esperaba.** Volvía en 0 ms, y el trazo en curso se pintaba unas 170 veces por segundo en un monitor de 60 Hz.
  - Ahora se espera al reloj del compositor con `DCompositionWaitForCompositorClock` (Windows 11, cargada con `GetProcAddress`). Si no existe, se usa `DwmFlush`.
  - Resultado: un pintado por fotograma, 61 por segundo.
- **Hallazgo 2: `Commit` se hacía cada vez más lento** cuanto más pantalla cubría el trazo en curso: hasta 84 ms, con tirones visibles. Pasaba igual sin ningún otro trazo; no tenía que ver con los 500.
  - Causa probable: la zona pintada de la superficie virtual quedaba hecha de cientos de rectángulos sueltos de unos 24×50 px.
  - Ahora la zona sucia del trazo en curso se redondea a casillas de 64 px.
  - Resultado: p99 de 63 ms → 1,5 ms y máximo de 92 ms → 9 ms.
- **Además, el trazo en curso solo construye los tramos cercanos a la zona que se repinta** (`BuildNear` en `render.cpp`), con margen para el suavizado y los extremos. Así el coste de cada pintado no crece con la longitud del trazo. La prueba compara la captura del trazo en curso con la del terminado: 0 píxeles distintos de unos 12 700.
- **Resultados (1920×1200 a 60 Hz, gráfica Intel):**

  | Medida | Resultado | Objetivo |
  |---|---|---|
  | Pintados por segundo con 500 trazos | 61 | 60 |
  | Trabajo por pintado | mediana 0,8 ms, p99 1,5 ms | menos de medio fotograma |
  | Soltar y deshacer un trazo corto | 5–7 ms | menos de un fotograma |
  | Soltar y deshacer un trazo que cruza la pantalla | 18–21 ms | instantáneo (< 0,1 s) |
  | Repintar los 500 trazos en 2560×1600 fuera de pantalla | 20 ms | < 0,1 s |

  - Soltar y deshacer un trazo que cruza la pantalla redibuja su rectángulo con lo que hay debajo; pasa una vez, sin nada en movimiento.
  - El repintado completo fuera de pantalla es el peor caso, tras perder la gráfica.
- **No probado en un monitor de 2560×1600 de verdad** (no lo hay). El coste por fotograma no depende del tamaño del monitor, porque solo se repinta el final del trazo. El repintado completo a ese tamaño sí se ha medido.
- **Memoria (en el proceso de la prueba, que además tiene su propia captura):**
  - los 500 trazos suman 44 MB: cubren todo el monitor y viven en texturas;
  - tras dibujar trazos grandes encima, el proceso se queda con unos 65 MB más, que no vuelven al borrar ni con `Trim`. No crecen con más trazos: es una reserva de la gráfica o de DirectComposition, no una fuga;
  - repintar por casillas de 512 px no lo cambió y se descartó;
  - en un uso normal (`entrada_real.ps1`), el reposo se queda en unos 53 MB.

## Fase 5: entrega

- **Versión 1.0.0:**
  - en el recurso de versión, con `OriginalFilename`;
  - icono del ejecutable para el Explorador. Lo genera `build.py` en `build\app.ico` con el mismo dibujo que el de la bandeja, en varios tamaños; el de 256 va en PNG;
  - el manifiesto ya estaba bien: Per-Monitor v2, `asInvoker` y Windows 10.
- **`build.py dist`:**
  1. Compila y comprueba que el exe pesa menos de 2 MB.
  2. Comprueba que solo importa bibliotecas de Windows, incluidas las de carga diferida. Las `api-ms-win-crt-*` son el runtime de C que trae Windows 10.
  3. Lo copia a `dist\Pizarra.exe` y escribe `Pizarra.exe.sha256`.
  4. Lo arranca desde una carpeta con espacios y acentos y lo cierra en orden con `WM_CLOSE`, el mismo camino que «Salir».
- **Compilación reproducible.** `build.py` pone a cero la fecha de enlace de la cabecera PE: el enlazador de Zig no acepta `--no-insert-timestamp`. Así, el mismo código da la misma huella SHA-256, y quien compile puede compararla.
- **Ventanas «siempre encima» de otros programas.**
  - Una que se abre después de dibujar quedaba delante del lienzo, y podía tapar la censura. Ya lo decía la fase 0, pero solo se reordenaba al entrar en modo dibujo.
  - Ahora, mientras hay lienzo, unos ganchos de eventos fuera de contexto (`SetWinEventHook`: primer plano, mostrar y reordenar, sin los de este proceso) piden una comprobación. Si hay una ventana visible *topmost* ajena por encima del lienzo y en su monitor, se reordena.
  - Sin lienzo no hay ganchos: el reposo sigue sin nada activo.
  - Probado en `entrada_real.ps1` con una ventana *topmost* de otro proceso que aparece sobre un trazo.
- **El fallo intermitente de «Pizarra translúcida: la censura sigue tapando» venía de la prueba:**
  - su ventana secreta, también *topmost*, se creaba después del lienzo y le quedaba delante;
  - el detector, con su rectángulo nuevo, lo confirmó: la fuga era exactamente el secreto;
  - la prueba ahora reordena como haría la app con una ventana ajena.
- **Privacidad del registro.** `build.py test` y `entrada_real.ps1` comprueban que el registro no contiene los textos que escriben, pegan o enseñan las pruebas.

### Objetivos del punto 7

Medidos en este equipo: Windows 11, 1920×1200 a 60 Hz, gráfica Intel.

| Objetivo | Resultado | Cómo |
|---|---|---|
| Arranque < 0,5 s | mediana 148 ms, el peor 154 ms (10 arranques) | `medidas.ps1`: línea «Lista en» del registro, desde la creación del proceso |
| Exe < 2 MB | 756 KB | `medidas.ps1`, `build.py dist` |
| Memoria en reposo < 60 MB | 44,5 MB al arrancar; 52,7 MB tras usarlo todo | `medidas.ps1`, `entrada_real.ps1` |
| En reposo: 0 fotogramas, 0 temporizadores, CPU ~0 | 0 commits, 0 pintados, 0 temporizadores, 0 ms de CPU en 3 s | integración (sección 10), `medidas.ps1` |
| Sin anotaciones, sin lienzo; lienzo solo donde se dibuja | 0 lienzos tras cada modo | integración |
| Trazo fluido con 500 trazos | 61 pintados/s; p99 1,5 ms por pintado | integración (sección 32) |
| Puntos intermedios del ratón y del lápiz | `GetPointerInfoHistory` | código; el lápiz real, sin probar |
| Una sola instancia | la segunda se cierra y la primera sigue | `medidas.ps1` |
| Pérdida del dispositivo gráfico | se reconstruye, sin fugas de la censura | integración (forzada) |
| Si la app muere, no bloquea los clics | tras `taskkill /F` en modo dibujo, debajo del cursor ya no hay lienzo | `medidas.ps1` |
| Sin red | no importa ni nombra bibliotecas de red, ni lleva direcciones; 0 conexiones TCP/UDP | `medidas.ps1` |
| Registros sin textos | no están los textos de las pruebas | `build.py test`, `entrada_real.ps1` |
| 2560×1600 | repintado completo en 20 ms fuera de pantalla | integración; no hay monitor así |

**Sin poder medir aquí:**
- dos gráficas (aquí solo hay una);
- suspensión: al volver se comprueba la gráfica y, si se perdió, se reconstruye. Sin prueba automática;
- bloqueo de sesión: no tiene código propio. Lo que se pierde (la captura, la gráfica) pasa por los mismos caminos que sí se prueban. Sin probar;
- conectar y quitar monitores, y cambiar la resolución o el escalado: se rehacen los monitores tras `WM_DISPLAYCHANGE` y `WM_DPICHANGED`, agrupados. Sin prueba automática;
- varios monitores, 4K y pantallas giradas;
- lápiz real;
- SmartScreen en otro equipo.

## Publicar: firma con SignPath y winget

- **Firma: SignPath Foundation**, gratis para código abierto.
  - Azure Artifact Signing no admite particulares de fuera de Estados Unidos y Canadá.
  - Un certificado OV pediría herramientas del SDK para firmar.
  - Lo que se firma lo compila GitHub Actions (`.github/workflows/compilar.yml`) desde la etiqueta: nunca un exe hecho en un equipo personal.
- **El flujo de GitHub Actions:**
  - pasa las pruebas del núcleo y `build.py dist`. Las de integración no, porque necesitan escritorio y captura;
  - con una etiqueta `vX.Y.Z` que coincida con `app.rc`, firma si están `SIGNPATH_API_TOKEN` y `SIGNPATH_ORGANIZATION_ID`, comprueba la firma y rehace la huella y los manifiestos (`build.py huella`);
  - deja la release **en borrador**: se publica a mano;
  - acciones fijadas por commit; solo el trabajo de la release puede escribir.
- **winget:**
  - `build.py dist` genera los tres manifiestos (versión, instalador `portable` con el comando `pizarra`, y descripción en `en-US`) en la ruta que tendrán en `microsoft/winget-pkgs`;
  - el idioma por defecto es inglés porque el repositorio de winget es en inglés y la app también lo tiene;
  - la dirección sale de `PIZARRA_REPO` (por defecto `Mateoaf/Pizarra`);
  - comprobados con `winget validate`.
- **La huella reproducible es la del exe sin firmar.** La firma cambia el archivo, así que la release publica la huella del firmado.
- **`build.py` ya no falla si `build\Pizarra.exe` está abierto:** enlaza a `.nuevo` y, si hace falta, renombra el abierto a `.viejo`.

### Publicada la 1.0.0 (2026-12-17)

- **Código público** en https://github.com/Mateoaf/Pizarra.
  - Antes de subirlo, se cambió el correo de todos los commits por el anónimo de GitHub.
  - El repositorio de GitHub tiene que ser SHA-1: con uno SHA-256 no se puede subir.
- **La 1.0.0 sale sin firma.** El formulario de SignPath Foundation pide «Reputation», pruebas de que el programa ya se usa, y un proyecto recién publicado no las tiene. Se pedirá más adelante.
- **Sin winget por ahora**, por decisión del usuario.
- **La compilación no es reproducible entre equipos.** La huella del exe de GitHub (`65C57828…`) no es la de este equipo (`417318BA…`). Hay dos causas:
  - los saltos de línea: GitHub saca los archivos con CRLF, y aquí varios están en LF. El manifiesto, por ejemplo, va dentro del exe byte a byte;
  - el icono de 256 en PNG: lo comprime `zlib`, que cambia con la versión de Python (3.13 en GitHub, 3.14 aquí).

  **Arreglado:**
  - `.gitattributes` fija LF en todos los archivos de texto;
  - el icono se genera una vez (`build.py icono`) y se guarda en `src/app/app.ico`;
  - el flujo de GitHub escribe la huella en el resumen de cada compilación. Solo se ve con la sesión iniciada; las releases sin firma la publican a la vista de todos.

  Comprobado: una copia sacada con CRLF, el trabajo de aquí y GitHub Actions (compilación número 5) dan la misma huella, `417318BA…`.
- **Publicar la release:** el usuario pulsó un botón que creó una versión nueva desde la etiqueta, sin archivos, en vez de publicar el borrador. Hubo que borrarla y publicar el borrador. Si se repite, explicar el botón exacto.

### Zoom en vivo (pasos 1 a 3; el usuario lo ha visto ampliado en Discord)

- **Se recupera el zoom en vivo**, descartado en la fase 3, porque lo pide el usuario.
  - Usa la lupa de Windows (`MagSetFullscreenTransform`, cargada con `GetProcAddress`). Lo de debajo sigue moviéndose.
  - Windows amplía la pantalla entera, también el lienzo y la censura. Así se evita el bucle de capturarse a sí misma.
- **`Ctrl+Alt+Z` y «Más» → «Zoom» abren el zoom en vivo.**
  - El zoom congelado sigue en `P` y luego `Ctrl+Alt+Z`, que con la pantalla congelada amplía esa imagen.
  - Un clic dentro del zoom en vivo lo congela para dibujar (más abajo).
- **La vista sigue siempre la posición real del cursor** (`core::FollowCursor`). Windows amplía también el cursor, así que, si la vista se apartara, el cursor podría quedar fuera de la zona visible.
- **Dentro del zoom en vivo no se dibuja directamente.**
  - Las teclas de la pizarra no hacen nada. `Esc` sale.
  - La rueda amplía de 1× a 4×, también con Ctrl.
- **Un clic congela lo que se ve y empieza el trazo.**
  - Con la lupa puesta, la captura de GDI sale ya ampliada, igual que la ve Discord. Comprobado aparte: un cuadro rojo sale al doble de tamaño.
  - No se puede tener lo de debajo sin ampliar sin quitar antes la lupa, y quitarla antes se vería un instante a 1× en Discord. Así que se congela la pantalla ampliada tal cual, a 1×, y la lupa se quita en el mismo fotograma.
  - La censura se lleva a las coordenadas de esa imagen ampliada antes de grabarla en ella.
  - A cambio, una vez congelado no se puede llevar la vista fuera de la zona que se veía. La rueda sí amplía más.
  - Al salir, la imagen se encoge con una animación hasta su sitio real (`frozenHome_`) y debajo queda la pantalla de verdad.
  - Comprobado con la captura de Discord (Desktop Duplication): en todos los fotogramas del clic la pantalla se ve igual.
- **Nunca se queda la pantalla ampliada.** La pantalla vuelve a 1×:
  - al salir con `Esc`, el atajo o «Más» → «Zoom»;
  - al salir del modo dibujo;
  - al cambiar los monitores;
  - al cerrar la app;
  - si la app falla (en el filtro de excepciones);
  - si se mata con `taskkill /F`: Windows lo hace solo al morir el proceso. Comprobado.

  Al salir, la lupa se suelta y la biblioteca se descarga.
- **Si la Lupa de Windows está abierta** (ventana `MagUIClass`), no se amplía: las dos usan la misma ampliación. Se avisa al usuario.
- **Memoria: unos 5–7 MB más tras el primer uso, y luego estable** (52 MB en reposo tras doce usos; 44,8 MB sin usarlo).
  - Son bibliotecas de Windows que la lupa carga y que se quedan, entre ellas las de comprobar firmas (`wintrust`, `cryptnet`).
  - Comprobado: ninguna conexión de red, ni con el zoom abierto ni después.
- **Sin temporizadores en reposo.** Solo hay uno, durante la animación de entrada y de salida (0,2 s). La vista sigue al ratón con los mensajes del lienzo.
