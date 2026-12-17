# Pizarra

Dibuja, señala y tapa cosas encima de tu pantalla mientras la compartes en Discord. Tú ves una barra de herramientas y tus notas; el público solo ve los dibujos.

Aunque está pensada para Discord, funciona igual con cualquier otra app de vídeo o grabación en Windows: Meet, Teams, Zoom, OBS…

## Empezar

1. Copia `Pizarra.exe` en cualquier carpeta y ábrelo con doble clic. No se instala nada.
2. Aparece una barra flotante y un icono en la bandeja del sistema (junto al reloj).
3. Pulsa `Ctrl+Alt+D` para dibujar con el ratón o el lápiz. `Esc` vuelve al ratón.

Necesita Windows 10 versión 2004 o posterior, de 64 bits. `Pizarra.exe` se descarga de las [releases](../../releases).

### Instalar con winget

```powershell
winget install Mateoaf.Pizarra
```

Después se abre escribiendo `pizarra` en `Win+R` o en una terminal (winget no crea acceso en el menú Inicio para los programas portátiles). Para actualizarla:

```powershell
winget upgrade Mateoaf.Pizarra
```

### El aviso de Windows al abrirlo

Las versiones de las *releases* van firmadas con un certificado de SignPath Foundation (ver la [política de firma](CODE_SIGNING.md)). Para verlo: clic derecho en `Pizarra.exe` → Propiedades → Firmas digitales.

Aun así, mientras el certificado gana reputación, Windows SmartScreen puede decir la primera vez «Windows protegió su PC». Para abrirlo:
1. Pulsa **Más información**. Debe salir «Editor: SignPath Foundation».
2. Pulsa **Ejecutar de todas formas**.

Solo pasa la primera vez.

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
| Zoom | `Ctrl+Alt+Z` |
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
  - varios monitores a la vez, monitores 4K y pantallas giradas.
- **Memoria.** Con cientos de trazos cubriendo toda la pantalla usa bastante más memoria (unos 100 MB más).

## Quitarla

1. Desmarca «Iniciar con Windows» en Ajustes, si lo marcaste.
2. Pulsa «Salir» en el menú de la bandeja.
3. Borra `Pizarra.exe`, o con winget: `winget uninstall Mateoaf.Pizarra`.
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

El resultado queda en `dist\Pizarra.exe`, con su huella en `dist\Pizarra.exe.sha256` y los manifiestos de winget en `dist\winget`.

La compilación es reproducible: con el mismo código sale la misma huella que la del exe sin firmar de GitHub Actions (`Pizarra-sin-firmar`). El de la *release* tiene otra huella, porque lleva además la firma.

Las pruebas se pasan con `build.py test`, `tests\entrada_real.ps1` y `tests\medidas.ps1`.

## Licencia

[MIT](LICENSE).
