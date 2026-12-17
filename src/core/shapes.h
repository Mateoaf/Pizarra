// Ayudas al dibujar: ajuste con Mayús y forma inteligente.
#pragma once
#include <vector>

#include "core/geom.h"
#include "core/scene.h"

namespace core {

// Mayús en líneas y flechas: el extremo se ajusta a 0, 45 o 90 grados, conservando la longitud.
Pt SnapAngle(Pt from, Pt to);
// Mayús en rectángulos y elipses: cuadrado o círculo, hacia donde se arrastra.
Pt SnapSquare(Pt from, Pt to);

// Forma inteligente: un trazo a mano alzada que se parece a una línea, flecha, rectángulo o elipse.
// Devuelve false si no se parece a ninguna con confianza. Las herramientas posibles son
// Line, Arrow, Rect y Ellipse; out recibe dos puntos (extremos o esquinas opuestas).
struct Shape {
    Tool tool = Tool::Pen;
    Pt a, b;
};
bool RecognizeShape(const std::vector<Pt>& pts, Shape* out);

// El cursor lleva quieto lo bastante como para convertir el trazo.
constexpr double kSmartHoldSeconds = 0.5;
constexpr float kSmartStillPx = 3.f;

}  // namespace core
