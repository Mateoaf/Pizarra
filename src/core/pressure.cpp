#include "core/pressure.h"

#include <algorithm>
#include <cmath>

#include "core/scene.h"

namespace core {

float PressureFactor(float p) { return 0.4f + 1.2f * std::clamp(p, 0.f, 1.f); }

bool HasPressure(const Stroke& s) {
    return s.tool == Tool::Pen && !s.pressure.empty() && s.pressure.size() == s.pts.size();
}

float MaxHalfWidth(const Stroke& s) { return s.width / 2 * (HasPressure(s) ? kMaxPressureFactor : 1.f); }

namespace {
constexpr float kPi = 3.14159265f;

void Arc(std::vector<Pt>* out, Pt c, float r, float from, float to) {  // de `from` a `to` (radianes), sin el primero
    int n = std::max(4, (int)std::ceil(std::fabs(to - from) * r / 2));
    for (int i = 1; i <= n; ++i) {
        float a = from + (to - from) * i / n;
        out->push_back({c.x + std::cos(a) * r, c.y + std::sin(a) * r});
    }
}
}  // namespace

std::vector<Pt> PressureOutline(const std::vector<Pt>& pts, const std::vector<float>& pressure, float width) {
    std::vector<Pt> out;
    if (pts.empty() || pressure.size() != pts.size()) return out;
    // La presión del lápiz tiembla: media de cada punto con sus vecinos.
    std::vector<float> pr(pressure.size());
    for (size_t i = 0; i < pr.size(); ++i) {
        float sum = pressure[i] * 2, n = 2;
        if (i > 0) sum += pressure[i - 1], ++n;
        if (i + 1 < pr.size()) sum += pressure[i + 1], ++n;
        pr[i] = sum / n;
    }
    float half = width / 2;
    if (pts.size() == 1) {
        Arc(&out, pts[0], half * PressureFactor(pr[0]), 0, 2 * kPi);
        return out;
    }
    // Centro y radio a lo largo de la curva suave (las mismas cuadráticas que SmoothPath).
    std::vector<Pt> c;
    std::vector<float> r;
    c.push_back(pts[0]);
    r.push_back(half * PressureFactor(pr[0]));
    size_t nq = pts.size() - 1;
    for (size_t i = 0; i < nq; ++i) {
        bool last = i + 1 == nq;
        Pt s = i == 0 ? pts[0] : Mid(pts[i], pts[i + 1]);
        Pt ctrl = last ? pts.back() : pts[i + 1];
        Pt e = last ? pts.back() : Mid(pts[i + 1], pts[i + 2]);
        float ps = i == 0 ? pr[0] : (pr[i] + pr[i + 1]) / 2;
        float pc = last ? pr.back() : pr[i + 1];
        float pe = last ? pr.back() : (pr[i + 1] + pr[i + 2]) / 2;
        int n = std::max(1, (int)std::ceil((Dist(s, ctrl) + Dist(ctrl, e)) / 2));
        for (int k = 1; k <= n; ++k) {
            float t = (float)k / n, u = 1 - t;
            Pt p = {u * u * s.x + 2 * u * t * ctrl.x + t * t * e.x, u * u * s.y + 2 * u * t * ctrl.y + t * t * e.y};
            if (Dist(p, c.back()) < 0.25f) continue;
            c.push_back(p);
            r.push_back(half * PressureFactor(u * u * ps + 2 * u * t * pc + t * t * pe));
        }
    }
    if (c.size() == 1) {
        Arc(&out, c[0], r[0], 0, 2 * kPi);
        return out;
    }
    // Normales: de la dirección entre vecinos.
    size_t n = c.size();
    std::vector<Pt> nor(n);
    for (size_t i = 0; i < n; ++i) {
        Pt d = c[std::min(i + 1, n - 1)] - c[i > 0 ? i - 1 : 0];
        float len = std::sqrt(d.x * d.x + d.y * d.y);
        nor[i] = len > 0 ? Pt{-d.y / len, d.x / len} : (i > 0 ? nor[i - 1] : Pt{0, 1});
    }
    // Lado izquierdo hacia delante, punta redonda, lado derecho hacia atrás y la otra punta.
    for (size_t i = 0; i < n; ++i) out.push_back(c[i] + nor[i] * r[i]);
    float aEnd = std::atan2(nor[n - 1].y, nor[n - 1].x);
    Arc(&out, c[n - 1], r[n - 1], aEnd, aEnd - kPi);
    for (size_t i = n; i-- > 0;) out.push_back(c[i] - nor[i] * r[i]);
    float aStart = std::atan2(-nor[0].y, -nor[0].x);
    Arc(&out, c[0], r[0], aStart, aStart - kPi);
    return out;
}

}  // namespace core
