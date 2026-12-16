// Geometría de los trazos. Coordenadas en píxeles físicos relativos al monitor.
#pragma once
#include <vector>

namespace core {

struct Pt {
    float x = 0, y = 0;
};
inline Pt operator+(Pt a, Pt b) { return {a.x + b.x, a.y + b.y}; }
inline Pt operator-(Pt a, Pt b) { return {a.x - b.x, a.y - b.y}; }
inline Pt operator*(Pt a, float k) { return {a.x * k, a.y * k}; }
inline Pt Mid(Pt a, Pt b) { return {(a.x + b.x) / 2, (a.y + b.y) / 2}; }

// Rectángulo [l, r) x [t, b). Vacío si r <= l o b <= t.
struct Box {
    float l = 0, t = 0, r = 0, b = 0;
    bool Empty() const { return r <= l || b <= t; }
};

float Dist(Pt a, Pt b);
float DistToSegment(Pt p, Pt a, Pt b);
Box Bounds(const std::vector<Pt>& pts);
Box Inflate(Box b, float d);
Box Union(Box a, Box b);  // un rectángulo vacío no cuenta
Box Intersect(Box a, Box b);
bool Intersects(Box a, Box b);
Box Normalized(Pt a, Pt b);  // rectángulo con esquinas a y b

// Filtro de entrada: un punto nuevo se acepta si se aleja al menos minDist del último.
bool AcceptPoint(const std::vector<Pt>& pts, Pt p, float minDist);

// Curva suave que pasa por el primer y el último punto: una cuadrática por punto intermedio,
// con control en el punto y extremo en el punto medio con el siguiente.
struct Quad {
    Pt ctrl, end;
};
std::vector<Quad> SmoothPath(const std::vector<Pt>& pts);

// Longitud de la polilínea.
float PathLength(const std::vector<Pt>& pts);
// Quita los últimos `len` píxeles de la polilínea (para que el cuerpo de la flecha acabe en la base de la punta).
std::vector<Pt> TrimEnd(const std::vector<Pt>& pts, float len);
// Punto a distancia `back` del final, recorriendo la polilínea hacia atrás.
Pt PointFromEnd(const std::vector<Pt>& pts, float back);

// ¿El trazo de una flecha es curvo? Se aparta de la recta entre extremos más de max(12 px, 8 % del largo).
bool IsCurved(const std::vector<Pt>& pts);

struct ArrowHead {
    Pt tip, left, right, base;
};
// Punta de flecha que acaba en `tip` y apunta en la dirección from→tip.
ArrowHead MakeArrowHead(Pt from, Pt tip, float width);
float ArrowHeadLength(float width);

// Grosor: el usuario elige píxeles «a 720p»; se convierten al monitor para que nada baje de ese tamaño al reducir.
float ScaleTo720(int monW, int monH);  // min(1280/ancho, 720/alto)
float WidthPx(float widthRef, int monW, int monH);
float BorderPx(float widthPx, int monW, int monH);  // borde de contraste

}  // namespace core
