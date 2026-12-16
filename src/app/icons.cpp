#include "app/icons.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {

// Lienzo ARGB premultiplicado con primitivas suavizadas por distancia.
struct Img {
    int n;
    std::vector<uint32_t> px;
    explicit Img(int size) : n(size), px((size_t)size * size, 0) {}

    void Blend(int x, int y, uint32_t argb, float cover) {
        if (cover <= 0) return;
        float a = ((argb >> 24) & 255) / 255.f * std::min(cover, 1.f);
        float s[3] = {(float)((argb >> 16) & 255), (float)((argb >> 8) & 255), (float)(argb & 255)};
        uint32_t& d = px[(size_t)y * n + x];
        float da = ((d >> 24) & 255) / 255.f;
        float dc[3] = {(float)((d >> 16) & 255), (float)((d >> 8) & 255), (float)(d & 255)};
        float oa = a + da * (1 - a);
        uint32_t o = (uint32_t)std::lround(oa * 255) << 24;
        for (int i = 0; i < 3; ++i) {
            float v = s[i] * a + dc[i] * (1 - a);  // premultiplicado
            o |= (uint32_t)std::clamp((int)std::lround(v), 0, 255) << (16 - 8 * i);
        }
        d = o;
    }
    // Pinta los píxeles cuya distancia con signo (negativa dentro) es < 0, con medio píxel de suavizado.
    template <class F> void Shape(uint32_t argb, F sdf) {
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) Blend(x, y, argb, 0.5f - sdf(x + 0.5f, y + 0.5f));
    }
    void Ring(float cx, float cy, float r, float thick, uint32_t argb) {
        Shape(argb, [=](float x, float y) { return std::fabs(std::hypot(x - cx, y - cy) - r) - thick / 2; });
    }
    void Capsule(float ax, float ay, float bx, float by, float r, uint32_t argb) {
        Shape(argb, [=](float x, float y) {
            float px = x - ax, py = y - ay, dx = bx - ax, dy = by - ay;
            float len2 = dx * dx + dy * dy;
            float t = len2 > 0 ? std::clamp((px * dx + py * dy) / len2, 0.f, 1.f) : 0.f;
            return std::hypot(px - dx * t, py - dy * t) - r;
        });
    }
    void RoundRect(float l, float t, float r, float b, float rad, uint32_t argb) {
        Shape(argb, [=](float x, float y) {
            float cx = (l + r) / 2, cy = (t + b) / 2, hx = (r - l) / 2 - rad, hy = (b - t) / 2 - rad;
            float qx = std::fabs(x - cx) - hx, qy = std::fabs(y - cy) - hy;
            return std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - rad;
        });
    }

    HICON ToIcon(bool cursor, int hotX, int hotY) const {
        BITMAPV5HEADER bi{};
        bi.bV5Size = sizeof bi;
        bi.bV5Width = n;
        bi.bV5Height = -n;
        bi.bV5Planes = 1;
        bi.bV5BitCount = 32;
        bi.bV5Compression = BI_BITFIELDS;
        bi.bV5RedMask = 0x00FF0000;
        bi.bV5GreenMask = 0x0000FF00;
        bi.bV5BlueMask = 0x000000FF;
        bi.bV5AlphaMask = 0xFF000000;
        void* bits = nullptr;
        HDC dc = GetDC(nullptr);
        HBITMAP color = CreateDIBSection(dc, (BITMAPINFO*)&bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        ReleaseDC(nullptr, dc);
        if (!color) return nullptr;
        memcpy(bits, px.data(), px.size() * 4);
        HBITMAP mask = CreateBitmap(n, n, 1, 1, nullptr);
        ICONINFO ii{};
        ii.fIcon = !cursor;
        ii.xHotspot = hotX;
        ii.yHotspot = hotY;
        ii.hbmMask = mask;
        ii.hbmColor = color;
        HICON icon = CreateIconIndirect(&ii);
        DeleteObject(color);
        DeleteObject(mask);
        return icon;
    }
};

}  // namespace

HCURSOR MakeWidthCursor(float diameter, uint32_t argb) {
    float d = std::clamp(diameter, 6.f, 120.f);
    int n = std::max(24, (int)std::ceil(d) + 8);
    if (n % 2) ++n;
    Img img(n);
    float c = n / 2.f, r = d / 2;
    img.Ring(c, c, r + 1.6f, 1.4f, 0xE0000000);       // contorno oscuro
    img.Ring(c, c, r, 2.0f, argb | 0xFF000000);         // color actual
    img.Ring(c, c, r - 1.6f, 1.2f, 0xC0FFFFFF);       // contorno claro
    img.Capsule(c, c, c, c, 1.6f, 0xFF000000);         // punto central
    img.Capsule(c, c, c, c, 0.7f, 0xFFFFFFFF);
    return (HCURSOR)img.ToIcon(true, n / 2, n / 2);
}

HICON MakeAppIcon(int size) {
    Img img(size);
    float k = size / 32.f;
    img.RoundRect(1 * k, 1 * k, 31 * k, 31 * k, 7 * k, 0xFF202124);
    img.Capsule(9 * k, 23 * k, 23 * k, 9 * k, 4.2f * k, 0xFF111111);
    img.Capsule(9 * k, 23 * k, 23 * k, 9 * k, 2.6f * k, 0xFFFFD60A);
    img.Capsule(24 * k, 24 * k, 24 * k, 24 * k, 2.4f * k, 0xFF00D8FF);
    return img.ToIcon(false, 0, 0);
}
