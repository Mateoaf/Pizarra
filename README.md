# Pizarra

Dibuja, señala y tapa cosas encima de tu pantalla mientras la compartes en Discord. Tú ves una barra de herramientas y tus notas; el público solo ve los dibujos.

Aunque está pensada para Discord, funciona igual con cualquier otra app de vídeo o grabación en Windows: Meet, Teams, Zoom, OBS…

## Empezar

1. Copia `Pizarra.exe` en cualquier carpeta y ábrelo con doble clic. No se instala nada.
2. Aparece una barra flotante y un icono en la bandeja del sistema (junto al reloj).
3. Pulsa `Ctrl+Alt+D` para dibujar con el ratón o el lápiz. `Esc` vuelve al ratón.

Necesita Windows 10 versión 2004 o posterior, de 64 bits. `Pizarra.exe` se descarga de las [releases](../../releases).

### El aviso de Windows al abrirlo

La Pizarra todavía no lleva firma digital, así que la primera vez Windows SmartScreen puede decir «Windows protegió su PC». Para abrirlo:
1. Pulsa **Más información**.
2. Pulsa **Ejecutar de todas formas**.

Solo pasa la primera vez.

Más adelante, las versiones se firmarán con un certificado gratuito de SignPath Foundation para proyectos de código abierto (ver la [política de firma](CODE_SIGNING.md)).

Para comprobar que el archivo es el original, compara su huella con la de `Pizarra.exe.sha256`, que va al lado:

```powershell
Get-FileHash .\Pizarra.exe -Algorithm SHA256
```

## Compartir

- **La pantalla entera:** el público ve tus dibujos encima de todo.
- **Solo una ventana:** en la barra, «Más» → «Espejo», elige la ventana, y comparte la ventana «Pizarra · espejo». Enseña esa ventana con tus dibujos encima.

| Lo ve el público | No lo ve |
|---|---|
| trazos, censura, foco, láser, zoom, pizarra, cuenta atrás, clics, halo del cursor y atajos enseñados | la barra, los menús, los avisos, los ajustes, tus notas y la vista a 720p |

## Atajos

**Funcionan siempre** (se cambian en Ajustes):

| | |
|---|---|
| Modo dibujo (si lo mantienes pulsado, solo mientras lo pulsas) | `Ctrl+Alt+D` |
| Foco: oscurece todo menos una zona | `Ctrl+Alt+F` |
| Láser sin dejar de usar el ratón | `Ctrl+Alt+L` |
| Ocultar las anotaciones | `Ctrl+Alt+H` |
| Borrar todo | `Ctrl+Alt+B` |
| Zoom en vivo (un clic lo congela para dibujar) | `Ctrl+Alt+Z` |
| Pizarra en blanco | `Ctrl+Alt+K` |
| Notas privadas | `Ctrl+Alt+N` |

**En modo dibujo:**

| | |
|---|---|
| Lápiz · subrayador · flecha · rectángulo | `1` `2` `3` `4` |
| Números · foco | `5` `6` |
| Elipse · línea · texto | `O` `N` `X` |
| Borrador · seleccionar · láser · censura | `E` `V` `L` `C` |
| Tinta que se borra sola | `T` |
| Menú circular de herramientas | clic derecho |
| Grosor | rueda |
| Recta, cuadrado o círculo perfectos | `Mayús` |
| Convertir en forma: acaba el trazo y quédate quieto medio segundo | |
| Deshacer · rehacer | `Ctrl+Z` · `Ctrl+Y` |
| Duplicar · borrar la selección | `Ctrl+D` · `Supr` |
| Congelar la pantalla | `P` |
| Página siguiente · anterior de la pizarra | `AvPág` · `RePág` |
| Copiar la pantalla · un recorte | `Ctrl+C` · `Ctrl+Mayús+C` |
| Guardar · abrir una sesión | `Ctrl+S` · `Ctrl+O` |
| Guardar como PNG | `Ctrl+Mayús+S` |

## Zoom

- **`Ctrl+Alt+Z` amplía la pantalla en vivo** con la lupa de Windows: lo de debajo sigue moviéndose, y tus dibujos y la censura se amplían con todo lo demás.
  - La zona ampliada sigue al cursor; llevándolo a un borde, ves ese borde.
  - La rueda amplía de 1× a 4×.
  - `Esc` o `Ctrl+Alt+Z` vuelven a 1×.
- **Un clic congela lo que se ve** y dibujas encima. Al salir, lo dibujado en el zoom se descarta y la imagen vuelve a su sitio.
- **Zoom sobre la pantalla congelada:** pulsa `P` y luego `Ctrl+Alt+Z`. Ahí la vista se puede llevar a cualquier parte de la pantalla, y `Ctrl+rueda` cambia el grosor.
- Si tienes abierta la Lupa de Windows, ciérrala antes: las dos usan la misma ampliación.
- El zoom en vivo solo se ve si compartes **la pantalla entera**. Con el espejo, el público ve la ventana sin ampliar.

En el botón «Más» de la barra están también:
- la cuenta atrás y la vista a 720p;
- el espejo;
- el fondo de la pizarra;
- enseñar al público tus clics, un halo en el cursor o los atajos que pulsas. Solo se enseñan las combinaciones con `Ctrl`, `Alt` o `Win`, nunca lo que escribes.

## Ajustes

Están en «Más» → «Ajustes…» o en el menú del icono de la bandeja: idioma, atajos, colores, grosor, tinta temporal, cuenta atrás, iniciar con Windows y opciones. Se aplican al momento.

Se guardan en `%APPDATA%\Pizarra`:
- `ajustes.txt`: también se puede editar a mano;
- `notas.txt`: tus notas privadas;
- `registro.txt`: un registro técnico del último arranque.

## Privacidad

- Sin red ni telemetría: no se conecta a nada.
- Las capturas de pantalla solo existen en memoria, salvo que las guardes tú.
- El registro técnico no guarda textos, imágenes ni títulos de ventanas.

## Límites conocidos

- **Censura.** Siempre es opaca, pero hay dos casos raros en que puede dejar ver lo que tapa. Si algo es de verdad secreto, ciérralo antes de compartir en vez de confiar solo en la censura.
  - Si el controlador de la gráfica se reinicia, pueden pasar unos fotogramas sin tapar hasta que la app se recupera.
  - Si la app fallara, quita todo lo que dibujó, censura incluida, para no dejarte la pantalla bloqueada.
- **Lo privado depende de Windows.** Que el público no vea la barra ni tus notas depende de una función de Windows 10 2004 o posterior. Si Windows no la permite, la app avisa.
- **Atajos.** No se pueden usar combinaciones que escriben un carácter con tu teclado (como `Ctrl+Alt+E`, que es `€` en el teclado español). Muchas de `Win` las reserva Windows.
- **Sin probar:**
  - la presión de un lápiz real (sí con lápiz simulado);
  - varios monitores a la vez (también el zoom en vivo), monitores 4K y pantallas giradas.
- **Memoria.** Con cientos de trazos cubriendo toda la pantalla usa bastante más memoria (unos 100 MB más).

## Quitarla

1. Desmarca «Iniciar con Windows» en Ajustes, si lo marcaste.
2. Pulsa «Salir» en el menú de la bandeja.
3. Borra `Pizarra.exe`.
4. Borra la carpeta `%APPDATA%\Pizarra`.

## Compilar

Solo hace falta Python. El compilador (Zig) se instala dentro del proyecto:

```powershell
python -m venv .venv
```

```powershell
.venv\Scripts\python -m pip install ziglang==0.17.1
```

```powershell
.venv\Scripts\python build.py dist
```

El resultado queda en `dist\Pizarra.exe`, con su huella en `dist\Pizarra.exe.sha256`.

La compilación es reproducible: el mismo código da exactamente el mismo exe en cualquier equipo, y por tanto la misma huella que el exe sin firmar que compila GitHub. Así cualquiera puede comprobar que lo publicado sale del código. La 1.0.0 es la excepción: se publicó antes de este arreglo.

Las pruebas se pasan con `build.py test`, `tests\entrada_real.ps1` y `tests\medidas.ps1`.

## Licencia

[MIT](LICENSE).
