#include "app/viewer.h"

#include <dwmapi.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "app/app.h"
#include "app/text.h"

namespace {
const wchar_t kClass[] = L"PizarraEspectador";
constexpr UINT kFrameMs = 100;

// Reduce una imagen BGRA: bilineal si es menos de la mitad (las letras quedan suaves), y si es más, la media de
// cada bloque de píxeles de origen (sin saltarse líneas).
void Downscale(const uint8_t* src, size_t pitch, int sw, int sh, uint32_t* dst, int dw, int dh) {
    auto row = [&](int y) { return (const uint32_t*)(src + (size_t)y * pitch); };
    if (sw < 2 * dw && sh < 2 * dh) {
        std::vector<int> x0(dw), ax(dw);
        for (int x = 0; x < dw; ++x) {
            float f = std::clamp((x + 0.5f) * sw / dw - 0.5f, 0.f, sw - 1.001f);
            x0[x] = (int)f;
            ax[x] = (int)((f - x0[x]) * 256);
        }
        for (int y = 0; y < dh; ++y) {
            float f = std::clamp((y + 0.5f) * sh / dh - 0.5f, 0.f, sh - 1.001f);
            int y0 = (int)f, ay = (int)((f - y0) * 256);
            const uint32_t *r0 = row(y0), *r1 = row(std::min(y0 + 1, sh - 1));
            uint32_t* out = dst + (size_t)y * dw;
            for (int x = 0; x < dw; ++x) {
                int i = x0[x], j = std::min(i + 1, sw - 1), bx = ax[x];
                int wa = (256 - bx) * (256 - ay) >> 8, wb = bx * (256 - ay) >> 8, wc = (256 - bx) * ay >> 8;
                int wd = 256 - wa - wb - wc;
                uint32_t A = r0[i], B = r0[j], C = r1[i], D = r1[j];
                uint32_t rb = ((A & 0xFF00FF) * wa + (B & 0xFF00FF) * wb + (C & 0xFF00FF) * wc + (D & 0xFF00FF) * wd) >> 8;
                uint32_t g = ((A & 0xFF00) * wa + (B & 0xFF00) * wb + (C & 0xFF00) * wc + (D & 0xFF00) * wd) >> 8;
                out[x] = 0xFF000000 | (rb & 0xFF00FF) | (g & 0xFF00);
            }
        }
        return;
    }
    std::vector<int> xs(dw + 1);
    for (int x = 0; x <= dw; ++x) xs[x] = (int)((long long)x * sw / dw);
    std::vector<uint32_t> acc((size_t)dw * 3);
    for (int y = 0; y < dh; ++y) {
        int ya = (int)((long long)y * sh / dh), yb = std::max(ya + 1, (int)((long long)(y + 1) * sh / dh));
        std::fill(acc.begin(), acc.end(), 0);
        for (int sy = ya; sy < yb; ++sy) {
            const uint32_t* r = row(sy);
            for (int x = 0; x < dw; ++x) {
                uint32_t rr = 0, gg = 0, bb = 0;
                for (int sx = xs[x]; sx < std::max(xs[x] + 1, xs[x + 1]); ++sx) {
                    rr += r[sx] >> 16 & 255;
                    gg += r[sx] >> 8 & 255;
                    bb += r[sx] & 255;
                }
                acc[x * 3] += rr;
                acc[x * 3 + 1] += gg;
                acc[x * 3 + 2] += bb;
            }
        }
        uint32_t* out = dst + (size_t)y * dw;
        for (int x = 0; x < dw; ++x) {
            uint32_t n = (uint32_t)(std::max(1, xs[x + 1] - xs[x]) * (yb - ya));
            out[x] = 0xFF000000 | (acc[x * 3] / n) << 16 | (acc[x * 3 + 1] / n) << 8 | acc[x * 3 + 2] / n;
        }
    }
}

std::vector<HMONITOR> AllMonitors() {
    std::vector<HMONITOR> v;
    EnumDisplayMonitors(nullptr, nullptr,
                        [](HMONITOR h, HDC, LPRECT, LPARAM l) -> BOOL {
                            ((std::vector<HMONITOR>*)l)->push_back(h);
                            return TRUE;
                        },
                        (LPARAM)&v);
    return v;
}
}  // namespace

Viewer::~Viewer() {
    if (hwnd_) {
        StopTimer(hwnd_, kTimerViewer);
        HWND h = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(h);
    }
    Release();
    dup_.Release();
    Log("Vista del espectador cerrada");
}

void Viewer::Release() {
    if (mem_) {
        if (oldBmp_) SelectObject(mem_, oldBmp_);
        DeleteDC(mem_);
    }
    if (dib_) DeleteObject(dib_);
    mem_ = nullptr;
    dib_ = nullptr;
    oldBmp_ = nullptr;
    bits_ = nullptr;
}

bool Viewer::SetSource(HMONITOR m) {
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(m, &mi)) return false;
    bool same = m == mon_ && EqualRect(&src_, &mi.rcMonitor);
    mon_ = m;
    src_ = mi.rcMonitor;
    int sw = src_.right - src_.left, sh = src_.bottom - src_.top;
    if (!same || !dupOk_) {
        // Desktop Duplication si da el monitor tal cual (sin girar); si no, GDI.
        dupOk_ = dup_.Init(m, false) && !dup_.Rotated() && dup_.Width() == sw && dup_.Height() == sh;
        if (!dupOk_) {
            dup_.Release();
            Log("Vista del espectador: sin Desktop Duplication, se usa GDI");
        }
    }
    // 720p con la forma del monitor (1152 x 720 en uno de 16:10).
    float k = std::min(1280.f / sw, 720.f / sh);
    int w = std::max(1, (int)std::lround(sw * k)), h = std::max(1, (int)std::lround(sh * k));
    if (w != iw_ || h != ih_ || !dib_) {
        Release();
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        HDC screen = GetDC(nullptr);
        mem_ = CreateCompatibleDC(screen);
        dib_ = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, (void**)&bits_, nullptr, 0);
        ReleaseDC(nullptr, screen);
        if (!mem_ || !dib_) return false;
        oldBmp_ = SelectObject(mem_, dib_);
        iw_ = w;
        ih_ = h;
    }
    std::vector<HMONITOR> all = AllMonitors();
    index_ = (int)(std::find(all.begin(), all.end(), m) - all.begin()) + 1;
    return true;
}

bool Viewer::Open(HMONITOR source) {
    static bool registered = [] {
        WNDCLASSW wc{};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClass;
        wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
        return RegisterClassW(&wc) != 0;
    }();
    (void)registered;
    if (!SetSource(source)) return false;
    // En otro monitor si lo hay (para no tapar lo que se enseña); si no, en una esquina.
    HMONITOR place = source;
    for (HMONITOR m : AllMonitors())
        if (m != source) {
            place = m;
            break;
        }
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(place, &mi);
    RECT work = mi.rcWork;
    float fit = std::min({1.f, (work.right - work.left) * (place == source ? 0.45f : 0.8f) / iw_,
                          (work.bottom - work.top) * (place == source ? 0.45f : 0.8f) / ih_});
    RECT r = {0, 0, (LONG)std::lround(iw_ * fit), (LONG)std::lround(ih_ * fit)};
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME;
    DWORD ex = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    AdjustWindowRectEx(&r, style, FALSE, ex);
    int w = r.right - r.left, h = r.bottom - r.top, m = 16;
    hwnd_ = CreateWindowExW(ex, kClass, L"", style, work.right - w - m, work.bottom - h - m, w, h, nullptr, nullptr,
                            GetModuleHandleW(nullptr), this);
    if (!hwnd_) return false;
    if (!g_showPanelsInCapture && !SetWindowDisplayAffinity(hwnd_, WDA_EXCLUDEFROMCAPTURE)) {
        Log("Vista del espectador: SetWindowDisplayAffinity falló (%lu); no se abre", GetLastError());
        HWND hh = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(hh);
        return false;
    }
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    UpdateTitle();
    CaptureNow();
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    StartTimer(hwnd_, kTimerViewer, kFrameMs);  // solo mientras está abierta
    Log("Vista del espectador abierta (%dx%d)", iw_, ih_);
    return true;
}

void Viewer::UpdateTitle() {
    if (hwnd_) SetWindowTextW(hwnd_, Fmt(S::ViewerTitle, std::to_wstring(index_)).c_str());
}

void Viewer::NextMonitor() {
    std::vector<HMONITOR> all = AllMonitors();
    if (all.empty()) return;
    size_t i = std::find(all.begin(), all.end(), mon_) - all.begin();
    if (SetSource(all[(i + 1) % all.size()])) {
        UpdateTitle();
        CaptureNow();
    }
}

bool Viewer::UseDuplication(bool on) {
    dup_.Release();
    int sw = src_.right - src_.left, sh = src_.bottom - src_.top;
    dupOk_ = on && dup_.Init(mon_, false) && !dup_.Rotated() && dup_.Width() == sw && dup_.Height() == sh;
    if (!dupOk_) dup_.Release();
    return dupOk_;
}

bool Viewer::CaptureNow() {
    if (!mem_) return false;
    if (dupOk_) {
        RECT self{};
        if (hwnd_) {
            GetWindowRect(hwnd_, &self);
            OffsetRect(&self, -src_.left, -src_.top);
        }
        int r = dup_.Poll([&](const uint8_t* bits, size_t pitch) {
            GdiFlush();
            Downscale(bits, pitch, dup_.Width(), dup_.Height(), bits_, iw_, ih_);
            ++frames_;
        }, hwnd_ ? &self : nullptr);
        if (r > 0 && hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        if (r >= 0) return true;
        dupOk_ = false;  // falló: GDI hasta que cambie el monitor
        dup_.Release();
        Log("Vista del espectador: Desktop Duplication falló, se usa GDI");
    }
    HDC screen = GetDC(nullptr);
    // HALFTONE promedia los píxeles, como el reescalado de una retransmisión; COLORONCOLOR se saltaría líneas.
    SetStretchBltMode(mem_, HALFTONE);
    SetBrushOrgEx(mem_, 0, 0, nullptr);
    bool ok = StretchBlt(mem_, 0, 0, iw_, ih_, screen, src_.left, src_.top, src_.right - src_.left, src_.bottom - src_.top,
                         SRCCOPY | CAPTUREBLT);
    ReleaseDC(nullptr, screen);
    GdiFlush();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    return ok;
}

const uint32_t* Viewer::Pixels(int* w, int* h) const {
    *w = iw_;
    *h = ih_;
    return bits_;
}

void Viewer::Paint(HDC dc) {
    RECT cr;
    GetClientRect(hwnd_, &cr);
    int cw = cr.right, ch = cr.bottom;
    if (!mem_ || cw <= 0 || ch <= 0) return;
    ++paints_;
    float k = std::min((float)cw / iw_, (float)ch / ih_);
    int w = (int)std::lround(iw_ * k), h = (int)std::lround(ih_ * k);
    int x = (cw - w) / 2, y = (ch - h) / 2;
    HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RECT bars[4] = {{0, 0, cw, y}, {0, y + h, cw, ch}, {0, y, x, y + h}, {x + w, y, cw, y + h}};
    for (RECT& b : bars)
        if (b.right > b.left && b.bottom > b.top) FillRect(dc, &b, black);
    if (w == iw_ && h == ih_) {
        BitBlt(dc, x, y, w, h, mem_, 0, 0, SRCCOPY);  // 1:1, lo mismo que ve quien mira a 720p
    } else {
        SetStretchBltMode(dc, HALFTONE);
        SetBrushOrgEx(dc, 0, 0, nullptr);
        StretchBlt(dc, x, y, w, h, mem_, 0, 0, iw_, ih_, SRCCOPY);
    }
}

LRESULT CALLBACK Viewer::Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)l)->lpCreateParams);
    auto* self = (Viewer*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (!self || self->hwnd_ != h) return DefWindowProcW(h, m, w, l);
    switch (m) {
    case WM_TIMER:
        if (w == kTimerViewer && !IsIconic(h)) self->CaptureNow();
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        self->Paint(dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONUP:
        self->NextMonitor();
        return 0;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;  // un clic no le quita el foco al programa activo
    case WM_DPICHANGED: {
        auto* r = (RECT*)l;
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_DISPLAYCHANGE:
        self->SetSource(MonitorFromRect(&self->src_, MONITOR_DEFAULTTONEAREST));
        self->UpdateTitle();
        return 0;
    case WM_CLOSE:
        PostMessageW(g_app.MainWindow(), WM_APP_CLOSED, 2, 0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
