"""Pizarra: dibuja sobre tu pantalla mientras la compartes en Discord (Windows).

Instalar:  pip install PySide6-Essentials
Abrir:     doble clic en pizarra.pyw

Ctrl+Alt+D  dibujar / volver al ratón (desde cualquier programa)
Ctrl+Alt+B  borrar todo               (desde cualquier programa)

Mientras dibujas:
  1 lápiz · 2 subrayador · 3 flecha · 4 rectángulo · 5 números · 6 foco
  T: tinta temporal (se borra sola) · Mayús: línea recta
  Rueda: grosor o tamaño del foco · Ctrl+Z: deshacer · Supr: borrar todo
  Ctrl+C: copiar la pantalla con los dibujos · Esc: volver al ratón
"""
import ctypes
import math
import sys
import threading
import time
from ctypes import wintypes
from dataclasses import dataclass

from PySide6.QtCore import QObject, QPointF, QRectF, QSize, Qt, QTimer, Signal
from PySide6.QtGui import (QColor, QCursor, QFont, QGuiApplication, QIcon, QPainter,
                           QPainterPath, QPen, QPixmap, QPolygonF)
from PySide6.QtWidgets import (QApplication, QButtonGroup, QFrame, QHBoxLayout,
                               QLabel, QMessageBox, QPushButton, QSlider, QWidget)

HERRAMIENTAS = ["Lápiz", "Subrayador", "Flecha", "Rectángulo", "Números", "Foco"]
LAPIZ, SUBRAYADOR, FLECHA, RECTANGULO, NUMERO, FOCO = range(6)
COLORES = ["#ffcc00", "#ff3b30", "#34c759", "#0a84ff", "#ffffff", "#111111"]
GROSOR_MIN, GROSOR_MAX = 2, 24
SEGUNDOS_VISIBLE, SEGUNDOS_FUNDIDO = 2.5, 0.6  # tinta temporal

ATAJO_DIBUJAR, ATAJO_BORRAR = 1, 2
ATAJOS = {ATAJO_DIBUJAR: "D", ATAJO_BORRAR: "B"}  # siempre con Ctrl+Alt

ES_WINDOWS = sys.platform == "win32"

# ---------------------------------------------------------------- Windows

if ES_WINDOWS:
    user32 = ctypes.WinDLL("user32", use_last_error=True)
    user32.GetWindowLongPtrW.argtypes = [wintypes.HWND, ctypes.c_int]
    user32.GetWindowLongPtrW.restype = ctypes.c_ssize_t
    user32.SetWindowLongPtrW.argtypes = [wintypes.HWND, ctypes.c_int, ctypes.c_ssize_t]
    user32.SetWindowLongPtrW.restype = ctypes.c_ssize_t
    user32.SetWindowDisplayAffinity.argtypes = [wintypes.HWND, wintypes.DWORD]
    user32.GetForegroundWindow.restype = wintypes.HWND
    user32.SetForegroundWindow.argtypes = [wintypes.HWND]


def atravesar_clics(ventana, activar):
    """Hace que los clics pasen (o no) a lo que hay debajo de la ventana."""
    if not ES_WINDOWS:
        return
    GWL_EXSTYLE, WS_EX_TRANSPARENT = -20, 0x20
    hwnd = int(ventana.winId())
    estilo = user32.GetWindowLongPtrW(hwnd, GWL_EXSTYLE)
    estilo = estilo | WS_EX_TRANSPARENT if activar else estilo & ~WS_EX_TRANSPARENT
    user32.SetWindowLongPtrW(hwnd, GWL_EXSTYLE, estilo)


def ocultar_en_capturas(ventana):
    """La ventana se ve en tu monitor, pero no en lo que compartes."""
    if ES_WINDOWS:
        WDA_EXCLUDEFROMCAPTURE = 0x11
        user32.SetWindowDisplayAffinity(int(ventana.winId()), WDA_EXCLUDEFROMCAPTURE)


class AtajosGlobales(QObject):
    """Escucha los atajos en un hilo aparte y avisa con señales de Qt."""
    pulsado = Signal(int)
    ocupado = Signal(str)

    def iniciar(self):
        if ES_WINDOWS:
            threading.Thread(target=self._escuchar, daemon=True).start()

    def _escuchar(self):
        MOD_ALT, MOD_CONTROL, MOD_NOREPEAT, WM_HOTKEY = 0x1, 0x2, 0x4000, 0x0312
        for id_, tecla in ATAJOS.items():
            if not user32.RegisterHotKey(None, id_, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, ord(tecla)):
                self.ocupado.emit(f"Ctrl+Alt+{tecla}")
        msg = wintypes.MSG()
        while user32.GetMessageW(ctypes.byref(msg), None, 0, 0) > 0:
            if msg.message == WM_HOTKEY:
                self.pulsado.emit(int(msg.wParam))


# ----------------------------------------------------------------- Trazos

@dataclass
class Trazo:
    herramienta: int
    color: QColor
    grosor: float
    puntos: list
    numero: int = 0
    fin: float = 0  # cuándo se terminó (solo tinta temporal)

    def zona(self):
        """Rectángulo que ocupa, con margen para el grosor y la punta de flecha."""
        xs, ys = [p.x() for p in self.puntos], [p.y() for p in self.puntos]
        m = self.grosor * 5 + 20
        return QRectF(min(xs) - m, min(ys) - m,
                      max(xs) - min(xs) + 2 * m, max(ys) - min(ys) + 2 * m)


def enderezar(a, b):
    """Mueve b para que la línea desde a quede a 0, 45 o 90 grados."""
    paso = math.pi / 4
    angulo = round(math.atan2(b.y() - a.y(), b.x() - a.x()) / paso) * paso
    largo = math.hypot(b.x() - a.x(), b.y() - a.y())
    return QPointF(a.x() + largo * math.cos(angulo), a.y() + largo * math.sin(angulo))


def contraste(color):
    return QColor("#111111") if color.lightness() > 80 else QColor("#ffffff")


def pintar(p, t):
    if t.herramienta == SUBRAYADOR:
        color = QColor(t.color)
        color.setAlpha(100)
        pintar_forma(p, t, color, t.grosor * 4)
    else:
        # Borde de contraste: se lee igual sobre fondo claro que oscuro.
        pintar_forma(p, t, contraste(t.color), t.grosor, borde=3)
        pintar_forma(p, t, t.color, t.grosor)


def pintar_forma(p, t, color, grosor, borde=0):
    p.setPen(QPen(color, grosor + borde, Qt.SolidLine, Qt.RoundCap, Qt.RoundJoin))
    p.setBrush(Qt.NoBrush)
    a, b = t.puntos[0], t.puntos[-1]

    if t.herramienta in (LAPIZ, SUBRAYADOR):
        if len(t.puntos) == 1:
            p.drawPoint(a)
            return
        camino = QPainterPath(a)
        for actual, siguiente in zip(t.puntos[1:], t.puntos[2:]):
            camino.quadTo(actual, (actual + siguiente) / 2)  # suaviza el trazo
        camino.lineTo(b)
        p.drawPath(camino)

    elif t.herramienta == RECTANGULO:
        p.drawRect(QRectF(a, b).normalized())

    elif t.herramienta == FLECHA:
        largo = math.hypot(b.x() - a.x(), b.y() - a.y())
        if largo < 1:
            return
        punta = min(grosor * 3 + 8, largo)
        ux, uy = (b.x() - a.x()) / largo, (b.y() - a.y()) / largo
        base = QPointF(b.x() - ux * punta, b.y() - uy * punta)
        lado = QPointF(-uy, ux) * punta * 0.5
        p.drawLine(a, base)
        p.setPen(QPen(color, 1 + borde, Qt.SolidLine, Qt.RoundCap, Qt.RoundJoin))
        p.setBrush(color)
        p.drawPolygon(QPolygonF([b, base + lado, base - lado]))

    elif t.herramienta == NUMERO:
        radio = 12 + grosor
        p.setPen(Qt.NoPen)
        p.setBrush(color)
        p.drawEllipse(b, radio + borde / 2, radio + borde / 2)
        if not borde:
            letra = QFont("Segoe UI")
            letra.setBold(True)
            letra.setPixelSize(int(radio * 1.2))
            p.setFont(letra)
            p.setPen(contraste(color))
            p.drawText(QRectF(b.x() - radio, b.y() - radio, 2 * radio, 2 * radio),
                       Qt.AlignCenter, str(t.numero))


# -------------------------------------------------------- Capa transparente

class Capa(QWidget):
    cambio = Signal()  # cambió el modo, la herramienta, el grosor o la tinta
    copiado = Signal()

    def __init__(self):
        super().__init__(None, Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool)
        self.setAttribute(Qt.WA_TranslucentBackground)
        self.setCursor(Qt.CrossCursor)
        self.setWindowTitle("Pizarra")
        self.herramienta, self.color, self.grosor = LAPIZ, QColor(COLORES[0]), 5
        self.trazos, self.actual = [], None
        self.temporal, self.temporales = False, []
        self.reloj = QTimer(self, interval=33)
        self.reloj.timeout.connect(self.desvanecer)
        self.setMouseTracking(True)
        self.raton = QPointF()
        self.dibujando = False
        self.ventana_anterior = None
        self.pantalla = None
        self.ir_a_pantalla(QGuiApplication.primaryScreen())

    def ir_a_pantalla(self, pantalla):
        if pantalla is None or pantalla == self.pantalla:
            return
        self.pantalla = pantalla
        self.trazos.clear()
        self.temporales.clear()
        # Un píxel menos de alto: si la cubre entera, Windows la trata como
        # un programa a pantalla completa.
        self.setGeometry(pantalla.geometry().adjusted(0, 0, 0, -1))
        self.rehacer_lienzo()

    # --- modo

    def alternar(self):
        self.poner_modo(not self.dibujando)

    def poner_modo(self, dibujar):
        if dibujar == self.dibujando:
            return
        if self.actual:
            self.terminar_trazo()
        self.dibujando = dibujar
        self.raton = QPointF(self.mapFromGlobal(QCursor.pos()))
        atravesar_clics(self, not dibujar)
        if dibujar:
            if ES_WINDOWS:
                self.ventana_anterior = user32.GetForegroundWindow()
            self.raise_()
            self.activateWindow()
        elif ES_WINDOWS and self.ventana_anterior:
            user32.SetForegroundWindow(self.ventana_anterior)
        self.update()
        self.cambio.emit()

    def elegir(self, herramienta=None, color=None, grosor=None, temporal=None):
        if herramienta is not None:
            self.herramienta = herramienta
        if color is not None:
            self.color = QColor(color)
        if grosor is not None:
            self.grosor = max(GROSOR_MIN, min(GROSOR_MAX, grosor))
        if temporal is not None:
            self.temporal = temporal
        self.update()
        self.cambio.emit()

    # --- trazos

    def rehacer_lienzo(self):
        """Los trazos terminados se guardan en una imagen para no repintarlos."""
        escala = self.pantalla.devicePixelRatio()
        self.lienzo = QPixmap(QSize(math.ceil(self.width() * escala),
                                    math.ceil(self.height() * escala)))
        self.lienzo.setDevicePixelRatio(escala)
        self.lienzo.fill(Qt.transparent)
        for t in self.trazos:
            self.pintar_en_lienzo(t)
        self.update()

    def pintar_en_lienzo(self, t):
        p = QPainter(self.lienzo)
        p.setRenderHint(QPainter.Antialiasing)
        pintar(p, t)
        p.end()

    def terminar_trazo(self):
        if self.temporal:
            self.actual.fin = time.monotonic()
            self.temporales.append(self.actual)
            self.reloj.start()
        else:
            self.trazos.append(self.actual)
            self.pintar_en_lienzo(self.actual)
        self.actual = None

    def opacidad(self, t):
        return 1 - (time.monotonic() - t.fin - SEGUNDOS_VISIBLE) / SEGUNDOS_FUNDIDO

    def desvanecer(self):
        for t in self.temporales[:]:
            opacidad = self.opacidad(t)
            if opacidad < 1:
                self.update(t.zona().toAlignedRect())
            if opacidad <= 0:
                self.temporales.remove(t)
        if not self.temporales:
            self.reloj.stop()

    def siguiente_numero(self):
        return 1 + max((t.numero for t in self.trazos + self.temporales), default=0)

    def deshacer(self):
        if self.temporales:
            self.temporales.pop()
            self.update()
        elif self.trazos:
            self.trazos.pop()
            self.rehacer_lienzo()

    def borrar(self):
        self.trazos.clear()
        self.temporales.clear()
        self.actual = None
        self.rehacer_lienzo()

    def copiar(self):
        """Copia el monitor con los dibujos, listo para pegar en el chat."""
        QGuiApplication.clipboard().setPixmap(self.pantalla.grabWindow(0))
        self.copiado.emit()

    def zona_foco(self):
        radio = 60 + self.grosor * 10
        return QRectF(self.raton.x() - radio, self.raton.y() - radio, 2 * radio, 2 * radio)

    # --- eventos

    def paintEvent(self, e):
        p = QPainter(self)
        # Con opacidad 1 de 255 no se nota, pero la ventana ya recibe los clics.
        p.setCompositionMode(QPainter.CompositionMode_Source)
        p.fillRect(e.rect(), QColor(0, 0, 0, 1 if self.dibujando else 0))
        p.setCompositionMode(QPainter.CompositionMode_SourceOver)
        p.drawPixmap(0, 0, self.lienzo)
        p.setRenderHint(QPainter.Antialiasing)
        for t in self.temporales:
            p.setOpacity(max(0, min(1, self.opacidad(t))))
            pintar(p, t)
        p.setOpacity(1)
        if self.actual:
            pintar(p, self.actual)
        if self.dibujando and self.herramienta == FOCO:
            sombra = QPainterPath()  # todo menos el círculo
            sombra.addRect(QRectF(self.rect()))
            sombra.addEllipse(self.zona_foco())
            p.fillPath(sombra, QColor(0, 0, 0, 178))

    def mousePressEvent(self, e):
        if e.button() == Qt.LeftButton and self.dibujando and self.herramienta != FOCO:
            self.actual = Trazo(self.herramienta, self.color, self.grosor, [e.position()])
            if self.herramienta == NUMERO:
                self.actual.numero = self.siguiente_numero()
            self.update(self.actual.zona().toAlignedRect())

    def mouseMoveEvent(self, e):
        if self.herramienta == FOCO:
            antes = self.zona_foco()
            self.raton = e.position()
            self.update(antes.united(self.zona_foco()).adjusted(-2, -2, 2, 2).toAlignedRect())
        t, punto = self.actual, e.position()
        if not t:
            return
        antes = t.zona()
        recta = (e.modifiers() & Qt.ShiftModifier
                 and t.herramienta in (LAPIZ, SUBRAYADOR, FLECHA))
        if recta:
            punto = enderezar(t.puntos[0], punto)
        if t.herramienta in (LAPIZ, SUBRAYADOR) and not recta:
            t.puntos.append(punto)
        else:
            t.puntos[1:] = [punto]
        self.update(antes.united(t.zona()).toAlignedRect())

    def mouseReleaseEvent(self, e):
        if e.button() == Qt.LeftButton and self.actual:
            zona = self.actual.zona()
            self.terminar_trazo()
            self.update(zona.toAlignedRect())

    def wheelEvent(self, e):
        self.elegir(grosor=self.grosor + (1 if e.angleDelta().y() > 0 else -1))

    def keyPressEvent(self, e):
        if e.key() == Qt.Key_Escape:
            self.poner_modo(False)
        elif e.key() == Qt.Key_Delete:
            self.borrar()
        elif e.key() == Qt.Key_Z and e.modifiers() & Qt.ControlModifier:
            self.deshacer()
        elif e.key() == Qt.Key_C and e.modifiers() & Qt.ControlModifier:
            self.copiar()
        elif e.key() == Qt.Key_T:
            self.elegir(temporal=not self.temporal)
        elif Qt.Key_1 <= e.key() <= Qt.Key_6:
            self.elegir(herramienta=e.key() - Qt.Key_1)


# ------------------------------------------------------------------ Barra

ESTILO = """
QFrame#barra { background: #202124; border: 1px solid #45474c; }
QLabel { color: #8b8e94; font-size: 16px; padding: 0 4px; }
QPushButton { color: #f1f3f4; background: transparent; border: none;
              border-radius: 6px; padding: 6px 8px; font-size: 13px; }
QPushButton:hover { background: #35373b; }
QPushButton:checked { background: #4c5bd4; }
QToolTip { color: #f1f3f4; background: #202124; border: 1px solid #45474c; }
"""


def icono_herramienta(herramienta):
    img = QPixmap(48, 48)
    img.fill(Qt.transparent)
    puntos = {
        LAPIZ: [(8, 34), (16, 12), (26, 34), (34, 14), (41, 28)],
        SUBRAYADOR: [(12, 24), (36, 24)],
        FLECHA: [(8, 40), (41, 7)],
        RECTANGULO: [(8, 12), (40, 36)],
        NUMERO: [(24, 24)],
    }.get(herramienta)
    p = QPainter(img)
    p.setRenderHint(QPainter.Antialiasing)
    if puntos:
        pintar(p, Trazo(herramienta, QColor("#f1f3f4"), 4, [QPointF(*xy) for xy in puntos], 1))
    else:  # foco
        p.setPen(Qt.NoPen)
        p.setBrush(QColor("#6b6e74"))
        p.drawRoundedRect(4, 8, 40, 32, 5, 5)
        p.setBrush(QColor("#f1f3f4"))
        p.drawEllipse(14, 14, 20, 20)
    p.end()
    return QIcon(img)


def icono_color(color):
    img = QPixmap(48, 48)
    img.fill(Qt.transparent)
    p = QPainter(img)
    p.setRenderHint(QPainter.Antialiasing)
    p.setPen(QPen(QColor("#8b8e94"), 2))
    p.setBrush(QColor(color))
    p.drawEllipse(6, 6, 36, 36)
    p.end()
    return QIcon(img)


class Barra(QFrame):
    def __init__(self, capa):
        # Hija de la capa para quedar siempre encima de ella; no acepta el foco
        # para no quitárselo al programa que estés usando.
        super().__init__(capa, Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
                         | Qt.Tool | Qt.WindowDoesNotAcceptFocus)
        self.capa, self.agarre = capa, None
        self.setObjectName("barra")
        self.setStyleSheet(ESTILO)
        self.setCursor(Qt.ArrowCursor)
        fila = QHBoxLayout(self)
        fila.setContentsMargins(6, 5, 6, 5)
        fila.setSpacing(2)

        asa = QLabel("⠿")
        asa.setToolTip("Arrastra para mover la barra")
        asa.setCursor(Qt.SizeAllCursor)
        fila.addWidget(asa)

        self.boton_modo = self.boton(fila, "Dibujar", "Dibujar / ratón (Ctrl+Alt+D)", capa.alternar)
        self.boton_modo.setCheckable(True)
        fila.addSpacing(6)

        self.grupo_herramientas = QButtonGroup(self)
        for i, nombre in enumerate(HERRAMIENTAS):
            b = self.boton(fila, icono_herramienta(i), f"{nombre} ({i + 1})",
                           lambda _=False, i=i: self.usar(herramienta=i))
            b.setCheckable(True)
            self.grupo_herramientas.addButton(b, i)
        fila.addSpacing(6)

        grupo_colores = QButtonGroup(self)
        for c in COLORES:
            b = self.boton(fila, icono_color(c), "Color", lambda _=False, c=c: self.usar(color=c))
            b.setCheckable(True)
            b.setChecked(c == COLORES[0])
            grupo_colores.addButton(b)
        fila.addSpacing(6)

        self.grosor = QSlider(Qt.Horizontal)
        self.grosor.setRange(GROSOR_MIN, GROSOR_MAX)
        self.grosor.setFixedWidth(80)
        self.grosor.setToolTip("Grosor o tamaño del foco (rueda del ratón)")
        self.grosor.valueChanged.connect(lambda v: capa.elegir(grosor=v))
        fila.addWidget(self.grosor)
        fila.addSpacing(6)

        self.boton_temporal = self.boton(
            fila, "Temporal", f"Lo que dibujes se borra solo a los {SEGUNDOS_VISIBLE:g} s (T)",
            lambda: self.usar(temporal=not capa.temporal))
        self.boton_temporal.setCheckable(True)
        self.boton(fila, "Deshacer", "Ctrl+Z", capa.deshacer)
        self.boton(fila, "Borrar", "Borrar todo (Ctrl+Alt+B)", capa.borrar)
        self.boton_copiar = self.boton(
            fila, "Copiar", "Copiar la pantalla con los dibujos (Ctrl+C)", capa.copiar)
        self.boton(fila, "✕", "Cerrar Pizarra", QApplication.quit)

        capa.cambio.connect(self.refrescar)
        capa.copiado.connect(self.avisar_copia)
        self.refrescar()

    def boton(self, fila, contenido, ayuda, accion):
        b = QPushButton()
        if isinstance(contenido, QIcon):
            b.setIcon(contenido)
            b.setIconSize(QSize(20, 20))
        else:
            b.setText(contenido)
        b.setToolTip(ayuda)
        b.clicked.connect(accion)
        fila.addWidget(b)
        return b

    def usar(self, **opciones):
        """Elegir herramienta o color también activa el dibujo."""
        self.capa.elegir(**opciones)
        self.capa.poner_modo(True)

    def avisar_copia(self):
        self.boton_copiar.setText("¡Listo!")
        QTimer.singleShot(1200, lambda: self.boton_copiar.setText("Copiar"))

    def refrescar(self):
        # Al activarse, la capa puede subir: la barra vuelve a ponerse encima.
        QTimer.singleShot(150, self.raise_)
        self.boton_modo.setChecked(self.capa.dibujando)
        self.grupo_herramientas.button(self.capa.herramienta).setChecked(True)
        self.boton_temporal.setChecked(self.capa.temporal)
        self.grosor.setValue(self.capa.grosor)

    def colocar(self):
        zona = self.capa.pantalla.availableGeometry()
        self.adjustSize()
        self.move(zona.center().x() - self.width() // 2, zona.top() + 12)

    def mousePressEvent(self, e):
        self.agarre = e.globalPosition().toPoint() - self.pos()

    def mouseMoveEvent(self, e):
        if self.agarre is not None:
            self.move(e.globalPosition().toPoint() - self.agarre)

    def mouseReleaseEvent(self, e):
        self.agarre = None


# --------------------------------------------------------------- Arranque

def main():
    app = QApplication(sys.argv)
    app.setStyle("Fusion")

    capa = Capa()
    barra = Barra(capa)
    capa.show()
    atravesar_clics(capa, True)
    barra.colocar()
    barra.show()
    ocultar_en_capturas(barra)

    def al_pulsar(atajo):
        if atajo == ATAJO_BORRAR:
            capa.borrar()
            return
        if not capa.dibujando:  # se dibuja en el monitor donde esté el ratón
            pantalla = QGuiApplication.screenAt(QCursor.pos())
            if pantalla and pantalla != capa.pantalla:
                capa.ir_a_pantalla(pantalla)
                barra.colocar()
        capa.alternar()

    atajos = AtajosGlobales()
    atajos.pulsado.connect(al_pulsar)
    atajos.ocupado.connect(lambda combo: QMessageBox.warning(
        barra, "Pizarra", f"Otro programa ya usa {combo}. Usa los botones de la barra "
        "o cambia la letra en ATAJOS, al principio de pizarra.pyw."))
    atajos.iniciar()
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
