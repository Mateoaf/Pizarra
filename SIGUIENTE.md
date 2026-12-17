# Para la próxima sesión

Leer esto primero; luego `CLAUDE.md`. No hace falta releer `PROMPT.md` entero: la Fase 4 está en su punto 8.

## Dónde estamos (2026-12-17)

- Fases 0, 1, 2 y 3 terminadas. Todo está en commits locales (el último es «Fase 3: decisiones y medidas»), sin subir a ningún remoto.
- Última pasada: 385 pruebas del núcleo, 161 de integración y 39 de entrada real; todas correctas.
- Medidas: exe de 598 KB. En reposo, 53,3 MB tras usarlo todo, y 60,9 MB mientras la copia de la pantalla sigue en el portapapeles. CPU en reposo, 0 ms.
- Las decisiones de cada fase están en `DECISIONES.md`.

## Pendiente del usuario

Probar la Fase 3 en una llamada de Discord y contar qué falla:

1. Zoom con `Ctrl+Alt+Z`: que se lea a 720p, que la animación sea fluida y que la censura tape siempre.
2. Congelar con `P` encima de un vídeo.
3. Pizarra con `Ctrl+Alt+K`: `AvPág`/`RePág` y el fondo translúcido.
4. La cuenta atrás la ven los demás; las notas (`Ctrl+Alt+N`) y la vista a 720p, no.
5. Comparar la vista a 720p con lo que enseña Discord.
6. Guardar y abrir una sesión con `Ctrl+S` y `Ctrl+O` (los cuadros de diálogo no se han probado).

Sin probar todavía: varios monitores, monitores 4K o girados, y el parpadeo de la cuenta atrás a ojo.

## Hecho después de la Fase 3

- Fase 3 aprobada en Discord por el usuario.
- Láser en modo ratón con `Ctrl+Alt+L`, terminado y probado (ver `DECISIONES.md`).

## Siguiente: Fase 4 «Ventana espejo y extras»

Según `PROMPT.md`: ventana espejo, resaltar clics, mostrar atajos (solo combinaciones con Ctrl, Alt o Win; nunca registrar pulsaciones), presión del lápiz y ajustes completos.

Primer paso: enseñar al usuario un plan corto de la Fase 4 y esperar a que lo apruebe.

## Avisos para trabajar

- Las pruebas de integración (`build.py test`) tardan unos minutos y mueven el ratón. Si el usuario usa el equipo durante la prueba, fallan las del láser, el foco y el zoom: hay que repetirla con el equipo quieto.
- Desktop Duplication solo se puede usar una vez por monitor en cada proceso. La vista a 720p y la captura de las pruebas compiten por ella, y `selftest.cpp` ya lo tiene en cuenta.
- La imagen del zoom se sube a la gráfica por franjas. Con `UpdateSubresource` de la imagen entera, el controlador de Intel se quedaba 13 MB.
