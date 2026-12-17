#include "core/view.h"

#include <algorithm>
#include <cmath>
#include <cwchar>

namespace core {

Box ZoomView::BoxToScreen(Box b) const {
    Pt a = ToScreen(Pt{b.l, b.t}), c = ToScreen(Pt{b.r, b.b});
    return {a.x, a.y, c.x, c.y};
}

Box ZoomView::BoxToImage(Box b) const {
    Pt a = ToImage(Pt{b.l, b.t}), c = ToImage(Pt{b.r, b.b});
    return {a.x, a.y, c.x, c.y};
}

ZoomView FollowCursor(Pt cursor, float zoom, float w, float h) {
    ZoomView v;
    v.zoom = std::clamp(zoom, kZoomMin, kZoomMax);
    Pt c = {std::clamp(cursor.x, 0.f, w), std::clamp(cursor.y, 0.f, h)};
    v.offset = c * (1 - 1 / v.zoom);
    return v;
}

ZoomView ClampView(ZoomView v, float w, float h) {
    v.zoom = std::clamp(v.zoom, kZoomMin, kZoomMax);
    v.offset.x = std::clamp(v.offset.x, 0.f, w - w / v.zoom);
    v.offset.y = std::clamp(v.offset.y, 0.f, h - h / v.zoom);
    return v;
}

static float FollowAxis(float o, float c0, float c1, float size, float zoom) {
    c0 = std::clamp(c0, 0.f, size);
    c1 = std::clamp(c1, 0.f, size);
    float k = 1 - 1 / zoom;
    float e = o - c0 * k;  // desajuste respecto a seguir el cursor
    if (c1 > c0) e *= size - c0 > 0 ? (size - c1) / (size - c0) : 0;
    else if (c1 < c0) e *= c0 > 0 ? c1 / c0 : 0;
    return c1 * k + e;
}

ZoomView FollowCursorFrom(const ZoomView& prev, Pt prevCursor, Pt cursor, float w, float h) {
    ZoomView v = prev;
    v.offset.x = FollowAxis(prev.offset.x, prevCursor.x, cursor.x, w, prev.zoom);
    v.offset.y = FollowAxis(prev.offset.y, prevCursor.y, cursor.y, h, prev.zoom);
    return ClampView(v, w, h);
}

ZoomView ZoomAt(const ZoomView& v, Pt cursor, float zoom, float w, float h) {
    Pt under = v.ToImage(cursor);
    ZoomView n;
    n.zoom = std::clamp(zoom, kZoomMin, kZoomMax);
    n.offset = under - cursor * (1 / n.zoom);
    return ClampView(n, w, h);
}

float StepZoom(float zoom, int steps) {
    float z = zoom * std::pow(kZoomStep, (float)steps);
    if (z < 1.1f) z = 1;
    return std::clamp(z, kZoomMin, kZoomMax);
}

bool ScaleCenterToIdentity(const ZoomView& from, Pt* center) {
    // pantalla = C + (imagen - C) * z  equivale a  (imagen - offset) * z  si C = offset * z / (z - 1).
    if (from.zoom <= 1.0001f) return false;
    *center = from.offset * (from.zoom / (from.zoom - 1));
    return true;
}

std::wstring FormatClock(int seconds) {
    if (seconds < 0) seconds = 0;
    wchar_t b[32];
    if (seconds >= 3600) std::swprintf(b, 32, L"%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
    else std::swprintf(b, 32, L"%d:%02d", seconds / 60, seconds % 60);
    return b;
}

int SecondsLeft(double end, double now) {
    double left = end - now;
    return left <= 0 ? 0 : (int)std::ceil(left - 1e-6);
}

}  // namespace core
