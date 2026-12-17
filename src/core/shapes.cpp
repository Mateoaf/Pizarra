#include "core/shapes.h"

#include <algorithm>
#include <cmath>

namespace core {

Pt SnapAngle(Pt from, Pt to) {
    Pt d = to - from;
    float len = std::hypot(d.x, d.y);
    if (len <= 0) return to;
    const float step = 3.14159265f / 4;
    float a = std::round(std::atan2(d.y, d.x) / step) * step;
    return {from.x + len * std::cos(a), from.y + len * std::sin(a)};
}

Pt SnapSquare(Pt from, Pt to) {
    Pt d = to - from;
    float side = std::max(std::fabs(d.x), std::fabs(d.y));
    return {from.x + (d.x < 0 ? -side : side), from.y + (d.y < 0 ? -side : side)};
}

namespace {

float MaxDeviation(const std::vector<Pt>& pts, size_t from, size_t to, Pt a, Pt b) {
    float dev = 0;
    for (size_t i = from; i <= to; ++i) dev = std::max(dev, DistToSegment(pts[i], a, b));
    return dev;
}

bool AsLine(const std::vector<Pt>& pts, Shape* out) {
    Pt a = pts.front(), b = pts.back();
    float chord = Dist(a, b);
    if (chord < 30) return false;
    if (MaxDeviation(pts, 0, pts.size() - 1, a, b) > std::max(6.f, 0.06f * chord)) return false;
    if (PathLength(pts) > chord * 1.15f) return false;  // va y vuelve
    *out = {Tool::Line, a, b};
    return true;
}

// Flecha dibujada de un trazo: el cuerpo hasta la punta y una barba que vuelve hacia atrás.
bool AsArrow(const std::vector<Pt>& pts, Shape* out) {
    Pt start = pts.front();
    size_t tip = 0;
    float far = 0;
    for (size_t i = 0; i < pts.size(); ++i)
        if (Dist(start, pts[i]) > far) far = Dist(start, pts[i]), tip = i;
    if (far < 40 || tip == pts.size() - 1) return false;
    Pt t = pts[tip];
    if (MaxDeviation(pts, 0, tip, start, t) > std::max(6.f, 0.07f * far)) return false;
    std::vector<Pt> barb(pts.begin() + tip, pts.end());
    float barbLen = PathLength(barb);
    if (barbLen < 0.08f * far || barbLen > 0.5f * far) return false;
    // La barba acaba detrás de la punta y a un lado del cuerpo.
    Pt u = (t - start) * (1.f / far), e = pts.back() - t;
    float back = -(e.x * u.x + e.y * u.y), side = std::fabs(e.x * -u.y + e.y * u.x);
    if (back < 0.3f * barbLen || side < 0.25f * barbLen) return false;
    *out = {Tool::Arrow, start, t};
    return true;
}

bool AsClosed(const std::vector<Pt>& pts, Shape* out) {
    Box b = Bounds(pts);
    float w = b.r - b.l, h = b.b - b.t;
    if (w < 24 || h < 24) return false;
    float diag = std::hypot(w, h);
    if (Dist(pts.front(), pts.back()) > std::max(24.f, 0.22f * diag)) return false;
    if (PathLength(pts) < 1.6f * (w + h)) return false;  // no da la vuelta completa
    float cx = (b.l + b.r) / 2, cy = (b.t + b.b) / 2, rx = w / 2, ry = h / 2, rmin = std::min(rx, ry);
    double rectErr = 0, ellErr = 0;
    int sides[4] = {};
    for (Pt p : pts) {
        float dl = std::fabs(p.x - b.l), dr = std::fabs(p.x - b.r), dt = std::fabs(p.y - b.t), db = std::fabs(p.y - b.b);
        float d = std::min({dl, dr, dt, db});
        rectErr += d / rmin;
        if (d == dl) ++sides[0];
        else if (d == dr) ++sides[1];
        else if (d == dt) ++sides[2];
        else ++sides[3];
        float k = std::sqrt((p.x - cx) * (p.x - cx) / (rx * rx) + (p.y - cy) * (p.y - cy) / (ry * ry));
        ellErr += std::fabs(k - 1);
    }
    rectErr /= pts.size();
    ellErr /= pts.size();
    for (int s : sides)
        if (s < (int)pts.size() / 16) return false;  // le falta un lado
    if (rectErr < ellErr && rectErr < 0.1) {
        *out = {Tool::Rect, {b.l, b.t}, {b.r, b.b}};
        return true;
    }
    if (ellErr <= rectErr && ellErr < 0.12) {
        *out = {Tool::Ellipse, {b.l, b.t}, {b.r, b.b}};
        return true;
    }
    return false;
}

// Reparte puntos cada `step` píxeles, para que la velocidad del trazo no pese en las medias.
std::vector<Pt> Resample(const std::vector<Pt>& pts, float step) {
    std::vector<Pt> out{pts.front()};
    float need = step;  // lo que falta para el siguiente punto
    for (size_t i = 1; i < pts.size(); ++i) {
        Pt a = pts[i - 1], b = pts[i];
        float d = Dist(a, b), pos = 0;
        while (d - pos >= need) {
            pos += need;
            out.push_back(a + (b - a) * (pos / d));
            need = step;
        }
        need -= d - pos;
    }
    if (Dist(out.back(), pts.back()) > 0.5f) out.push_back(pts.back());
    return out;
}

}  // namespace

bool RecognizeShape(const std::vector<Pt>& raw, Shape* out) {
    if (raw.size() < 2 || PathLength(raw) < 30) return false;
    std::vector<Pt> pts = Resample(raw, 3);
    return AsLine(pts, out) || AsArrow(pts, out) || AsClosed(pts, out);
}

}  // namespace core
