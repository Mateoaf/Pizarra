# Para la próxima sesión

Leer esto primero; luego `CLAUDE.md`. No hace falta releer `PROMPT.md` entero: la Fase 5 está en su punto 8.

## Dónde estamos (2026-12-17)

- Fases 0 a 4 terminadas. Todo está en commits locales, el último «Fase 4: cerrar en orden con WM_CLOSE y taskkill», sin subir a ningún remoto.
- **Última pasada, todas correctas:**
  - 422 pruebas del núcleo;
  - 233 de integración;
  - 44 de entrada real.
- **Medidas:**
  - exe de 690 KB;
  - en reposo, 52,7 MB tras usarlo todo, y 60,7 MB mientras la copia de la pantalla sigue en el portapapeles;
  - CPU en reposo, 0 ms.
  - En reposo no hay temporizadores, ni ratón ni teclado en bruto, ni ganchos.
- Las decisiones de cada fase están en `DECISIONES.md`.

## Hecho en la Fase 4

1. **Ventana espejo** («Más» → «Espejo»). Está hecha con dos miniaturas de DWM: la ventana y el lienzo. El usuario la confirmó en Discord.
2. **Resaltar clics** (aros) **y halo del cursor**, animados por DWM, sin temporizadores («Más» → «Enseñar»).
3. **Mostrar atajos:** solo combinaciones con Ctrl, Alt o Win, sin AltGr. Nunca se guardan las pulsaciones.
4. **Presión del lápiz:** el grosor varía con la presión, y se guarda en las sesiones (campo `presion`).
5. **Ventana de ajustes** privada, aplicada al momento: idioma, inicio con Windows, atajos con captura y aviso de «ocupado», paleta, grosor, tinta temporal, cuenta atrás y opciones.
6. **Cerrar en orden** con `WM_CLOSE` y `taskkill` sin `/F`.

## Pendiente del usuario

Probar en una llamada de Discord:

1. Los aros de los clics, el halo y la burbuja de atajos. ¿Se ven bien a 720p? ¿Molestan?
2. La ventana de ajustes:
   - que no salga en la captura;
   - que cambiar un atajo funcione;
   - que al acabar el foco vuelva a la ventana anterior.
3. Con un lápiz de verdad, si lo hay: que apretar más haga el trazo más grueso. Esto no se ha podido probar con un lápiz sintético (ver `DECISIONES.md`).
4. Lo pendiente de la Fase 3: zoom a 720p, congelar sobre vídeo, pizarra, y los diálogos de guardar y abrir una sesión.

Sin probar todavía: varios monitores, monitores 4K o girados, y el parpadeo de la cuenta atrás a ojo.

## Siguiente: Fase 5 «Entrega»

Según `PROMPT.md`:
- medir los objetivos del punto 7;
- un único `Pizarra.exe` portátil que se abre con doble clic;
- un `README.md` breve con uso y atajos, que explique el aviso de Windows al abrir un exe sin firma.

Primer paso: enseñar al usuario un plan corto y esperar a que lo apruebe.

## Avisos para trabajar

- **Las pruebas de integración** (`build.py test`) tardan unos 3 minutos y mueven el ratón.
  - Si el usuario usa el equipo durante la prueba, fallan las del láser, el foco y el zoom: hay que repetirla con el equipo quieto.
  - Si Windows quita la duplicación de pantalla (por un cambio de pantalla), las comprobaciones de captura fallan, pero ya no revientan.
- **La prueba no registra los atajos globales al empezar.** La sección 30 los registra para probar los ajustes, así que no hay que ejecutarla con otra Pizarra abierta.
- **Desktop Duplication** solo se puede usar una vez por monitor en cada proceso. La vista a 720p y la captura de las pruebas compiten por ella, y `selftest.cpp` ya lo tiene en cuenta.
- **El zoom** sube la imagen a la gráfica por franjas. Con `UpdateSubresource` de la imagen entera, el controlador de Intel se quedaba 13 MB.
- **Con Discord abierto,** Windows pinta un cursor por software que sale en la captura. Por eso las ventanas de prueba usan un cursor transparente (`TestCursor`).
