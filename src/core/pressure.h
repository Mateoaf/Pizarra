// Presión del lápiz: el lápiz digital da la presión de cada punto (0..1) y el trazo cambia de grosor. Con el ratón
// o el dedo no hay presión y el trazo es de grosor fijo, como siempre.
#pragma once
#include <vector>

#include "core/geom.h"

namespace core {

struct Stroke;

// Factor de grosor para una presión: 0,4 sin apretar, 1 a media presión y 1,6 apretando del todo.
float PressureFactor(float pressure);
constexpr float kMaxPressureFactor = 1.6f;
// ¿El trazo lleva presión válida (una por punto)?
bool HasPressure(const Stroke& s);
// Mitad del grosor mayor que puede tener el trazo (para saber qué repintar).
float MaxHalfWidth(const Stroke& s);
// Contorno cerrado del trazo de grosor variable: sigue la misma curva suave que el trazo normal, con extremos
// redondos. Se rellena (con borde de contraste, si lo hay) en vez de trazarse.
std::vector<Pt> PressureOutline(const std::vector<Pt>& pts, const std::vector<float>& pressure, float width);

}  // namespace core
