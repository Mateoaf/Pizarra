// Vista del zoom congelado: qué parte de la imagen capturada se ve y a qué escala.
// pantalla = (imagen - offset) * zoom. Coordenadas en píxeles físicos del monitor.
#pragma once
#include <string>

#include "core/geom.h"

namespace core {

constexpr float kZoomMin = 1.f, kZoomMax = 4.f, kZoomStep = 1.25f, kZoomStart = 2.f;

struct ZoomView {
    float zoom = 1;
    Pt offset;  // punto de la imagen que queda en la esquina superior izquierda
    Pt ToScreen(Pt img) const { return (img - offset) * zoom; }
    Pt ToImage(Pt screen) const { return offset + screen * (1 / zoom); }
    Box BoxToScreen(Box b) const;
    Box BoxToImage(Box b) const;
};

// La vista sigue al cursor: el punto de la imagen bajo el cursor es el que está en esa misma posición de la
// pantalla sin ampliar. Así, llevar el cursor a un borde enseña ese borde de la imagen.
ZoomView FollowCursor(Pt cursor, float zoom, float w, float h);
// Siguiente ampliación al girar la rueda (pasos de 1,25, entre 1 y 4; cerca de 1 se queda en 1).
float StepZoom(float zoom, int steps);
// Centro de una escala que lleva la vista `from` a la vista sin ampliar (para la animación de salida):
// devuelve false si no hace falta animar (ya está a 1).
bool ScaleCenterToIdentity(const ZoomView& from, Pt* center);

// Cuenta atrás: «m:ss», o «h:mm:ss» desde una hora. Los negativos cuentan como 0.
std::wstring FormatClock(int seconds);
// Segundos que quedan (redondeando hacia arriba) si terminó en `end` y ahora es `now`.
int SecondsLeft(double end, double now);

}  // namespace core
