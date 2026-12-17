# Para la próxima sesión

Leer esto primero; luego `CLAUDE.md`. El uso para el usuario final está en `README.md`.

## Dónde estamos (2026-12-17)

- **Fases 0 a 5 terminadas, y zoom en vivo: versión 1.1.0**, publicada en GitHub.
  - El zoom en vivo (`Ctrl+Alt+Z`) usa la lupa de Windows; un clic lo congela para dibujar. El usuario lo ha visto ampliado en Discord. Las decisiones, en `DECISIONES.md`, «Zoom en vivo».
- **Para repartir:** `build.py dist` deja `dist\Pizarra.exe` y `dist\Pizarra.exe.sha256`. La compilación es reproducible entre equipos: GitHub y este equipo dan la misma huella. La 1.0.0 publicada es anterior y no coincide.
- **Última pasada, todas correctas:**
  - 422 pruebas del núcleo;
  - 262 de integración;
  - 51 de entrada real;
  - 9 de `tests\medidas.ps1`.
- **Medidas** (la tabla del punto 7 está en `DECISIONES.md`, «Fase 5: entrega»):
  - arranque en 148 ms de mediana;
  - en reposo, 44,5 MB al arrancar y 57 MB tras usarlo todo (el zoom en vivo deja unos 5–7 MB de bibliotecas de Windows); CPU 0 ms;
  - 61 pintados por segundo con 500 trazos;
  - sin red;
  - tras `taskkill /F` en modo dibujo no queda lienzo.

## Hecho en la Fase 5

1. `tests\medidas.ps1`:
   - arranque (10 veces), tamaño, bibliotecas y conexiones de red;
   - memoria y CPU al arrancar;
   - una sola instancia;
   - `taskkill /F` en modo dibujo.
2. Prueba de estrés con 500 trazos. El trazo en curso pasa a un pintado por fotograma (`WaitFrame`) y su zona sucia a casillas de 64 px: sin tirones.
3. Una ventana «siempre encima» de otro programa ya no tapa el lienzo, ni por tanto la censura: ganchos de eventos solo mientras hay lienzo.
4. Versión 1.0.0, icono del exe, `build.py dist` con sus comprobaciones y `README.md`.

## Pendiente del usuario

0. **Publicado en GitHub:** https://github.com/Mateoaf/Pizarra, con licencia MIT y las versiones 1.0.0 y 1.1.0 sin firma.
   - La firma con SignPath Foundation, más adelante: su formulario pide pruebas de uso («Reputation»).
   - winget: el usuario decidió no usarlo por ahora. `build.py dist` sigue generando los manifiestos por si acaso.
   - Los commits llevan el correo anónimo de GitHub. La rama local `respaldo-correo-antiguo` tiene el correo de la universidad: no subirla nunca.

1. Copiar `dist\Pizarra.exe` a **otro equipo** y comprobar:
   - el aviso de SmartScreen, y que «Más información» → «Ejecutar de todas formas» lo abre;
   - que `Get-FileHash` da la huella de `Pizarra.exe.sha256`.
2. En una llamada de Discord: una ventana «siempre encima» (por ejemplo un vídeo en modo imagen en imagen) abierta después de dibujar debe quedar debajo de los trazos.
3. En una llamada de Discord: hacer clic dentro del zoom en vivo para congelarlo y dibujar.
4. Lo que sigue sin probar desde fases anteriores:
   - lápiz real con presión;
   - varios monitores, 4K o girados;
   - suspensión, bloqueo de sesión y cambios de resolución o escalado con la app abierta;
   - el parpadeo de la cuenta atrás a ojo.

## Avisos para trabajar

- **Las pruebas de integración** (`build.py test`) tardan unos 3 minutos y mueven el ratón.
  - Si el usuario usa el equipo durante la prueba, fallan las del láser, el foco y el zoom: hay que repetirla con el equipo quieto.
  - Si Windows quita la duplicación de pantalla (por un cambio de pantalla), las comprobaciones de captura fallan, pero ya no revientan.
- **`entrada_real.ps1` y `medidas.ps1`** esperan a que el equipo esté quieto, y no se ejecutan si hay otra Pizarra abierta.
  - `medidas.ps1` guarda y devuelve `ajustes.txt` y `notas.txt`.
  - Solo cierra los procesos que abre, por su PID.
- **Ventanas de prueba «siempre encima»:** la app no reordena las de su propio proceso. Si una prueba crea una después del lienzo, tiene que subir el lienzo ella misma (ver la sección de la pizarra translúcida en `selftest.cpp`).
- **La prueba no registra los atajos globales al empezar.** La sección 30 los registra para probar los ajustes, así que no hay que ejecutarla con otra Pizarra abierta.
- **Desktop Duplication** solo se puede usar una vez por monitor en cada proceso. La vista a 720p y la captura de las pruebas compiten por ella, y `selftest.cpp` ya lo tiene en cuenta.
- **Con la lupa puesta, la captura de GDI sale ya ampliada.** Por eso el clic en el zoom en vivo congela la pantalla ampliada tal cual. Las pruebas que miden con GDI (`entrada_real.ps1`) preguntan la ampliación a la lupa.
- **El zoom** sube la imagen a la gráfica por franjas. Con `UpdateSubresource` de la imagen entera, el controlador de Intel se quedaba 13 MB.
- **Con Discord abierto,** Windows pinta un cursor por software que sale en la captura. Por eso las ventanas de prueba usan un cursor transparente (`TestCursor`).
- **Memoria con muchos trazos:** tras trazos grandes sobre 500 trazos, el proceso se queda con unos 65 MB más, que no vuelven. Es una reserva de la gráfica, no una fuga (ver `DECISIONES.md`).
