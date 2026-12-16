#include "core/geom.h"

#include <algorithm>
#include <cmath>

namespace core {

float Dist(Pt a, Pt b) { return std::hypot(a.x - b.x, a.y - b.y); }

float DistToSegment(Pt p, Pt a, Pt b) {
    Pt ab = b - a;
    float len2 = ab.x * ab.x + ab.y * ab.y;
    if (len2 <= 0) return Dist(p, a);
    float t = std::clamp(((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / len2, 0.f, 1.f);
    return Dist(p, a + ab * t);
}

Box Bounds(const std::vector<Pt>& pts) {
    if (pts.empty()) return {};
    Box b{pts[0].x, pts[0].y, pts[0].x, pts[0].y};
    for (Pt p : pts) {
        b.l = std::min(b.l, p.x);
        b.t = std::min(b.t, p.y);
        b.r = std::max(b.r, p.x);
        b.b = std::max(b.b, p.y);
    }
    return b;
}

Box Inflate(Box b, float d) { return {b.l - d, b.t - d, b.r + d, b.b + d}; }

Box Union(Box a, Box b) {
    if (a.Empty()) return b;
    if (b.Empty()) return a;
    return {std::min(a.l, b.l), std::min(a.t, b.t), std::max(a.r, b.r), std::max(a.b, b.b)};
}

Box Intersect(Box a, Box b) {
    Box r{std::max(a.l, b.l), std::max(a.t, b.t), std::min(a.r, b.r), std::min(a.b, b.b)};
    return r.Empty() ? Box{} : r;
}

bool Intersects(Box a, Box b) { return !Intersect(a, b).Empty(); }

Box Normalized(Pt a, Pt b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)}; }

bool AcceptPoint(const std::vector<Pt>& pts, Pt p, float minDist) {
    return pts.empty() || Dist(pts.back(), p) >= minDist;
}

std::vector<Quad> SmoothPath(const std::vector<Pt>& pts) {
    std::vector<Quad> q;
    if (pts.size() < 2) return q;
    for (size_t i = 1; i + 1 < pts.size(); ++i) q.push_back({pts[i], Mid(pts[i], pts[i + 1])});
    q.push_back({pts.back(), pts.back()});  // último tramo recto hasta el final
    return q;
}

float PathLength(const std::vector<Pt>& pts) {
    float len = 0;
    for (size_t i = 1; i < pts.size(); ++i) len += Dist(pts[i - 1], pts[i]);
    return len;
}

std::vector<Pt> TrimEnd(const std::vector<Pt>& pts, float len) {
    if (pts.size() < 2) return pts;
    std::vector<Pt> out(pts);
    while (out.size() >= 2) {
        Pt a = out[out.size() - 2], b = out.back();
        float d = Dist(a, b);
        if (d > len) {
            out.back() = a + (b - a) * ((d - len) / d);
            return out;
        }
        len -= d;
        out.pop_back();
    }
    return out;
}

Pt PointFromEnd(const std::vector<Pt>& pts, float back) {
    if (pts.empty()) return {};
    for (size_t i = pts.size() - 1; i > 0; --i) {
        float d = Dist(pts[i - 1], pts[i]);
        if (d >= back) return pts[i] + (pts[i - 1] - pts[i]) * (back / d);
        back -= d;
    }
    return pts.front();
}

bool IsCurved(const std::vector<Pt>& pts) {
    if (pts.size() < 3) return false;
    Pt a = pts.front(), b = pts.back();
    float len = Dist(a, b), dev = 0;
    for (Pt p : pts) dev = std::max(dev, DistToSegment(p, a, b));
    return dev > std::max(12.f, 0.08f * len);
}

float ArrowHeadLength(float width) { return width * 2.5f + 10.f; }

ArrowHead MakeArrowHead(Pt from, Pt tip, float width) {
    float len = ArrowHeadLength(width);
    float d = Dist(from, tip);
    Pt u = d > 0 ? (tip - from) * (1.f / d) : Pt{1, 0};
    Pt n{-u.y, u.x};
    Pt base = tip - u * len;
    float half = len * 0.55f;
    return {tip, base + n * half, base - n * half, base};
}

float ScaleTo720(int monW, int monH) {
    if (monW <= 0 || monH <= 0) return 1.f;
    return std::min(1280.f / monW, 720.f / monH);
}

float WidthPx(float widthRef, int monW, int monH) { return widthRef / ScaleTo720(monW, monH); }

float BorderPx(float widthPx, int monW, int monH) {
    return std::max(1.f / ScaleTo720(monW, monH), 0.3f * widthPx);
}

}  // namespace core
