#include "app/gfx.h"

#include <d2d1_1helper.h>
#include <dcompanimation.h>
#include <dwmapi.h>

#include <algorithm>

Gfx g_gfx;
bool g_deviceLost = false;

bool CheckDevice(HRESULT hr, const char* what) {
    if (SUCCEEDED(hr)) return true;
    Log("ERROR 0x%08lX en %s", (unsigned long)hr, what);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET || hr == D2DERR_RECREATE_TARGET ||
        hr == DXGI_ERROR_DEVICE_HUNG || g_gfx.Lost())
        g_deviceLost = true;
    return false;
}

bool Gfx::Create() {
    // Gráfica de bajo consumo: en portátiles con dos gráficas gasta tres veces menos memoria (fase 0).
    Com<IDXGIFactory6> f6;
    Com<IDXGIAdapter1> adapter;
    if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory6), (void**)f6.put())))
        f6->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_MINIMUM_POWER, __uuidof(IDXGIAdapter1), (void**)adapter.put());
    D3D_FEATURE_LEVEL fl[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0,
                              D3D_FEATURE_LEVEL_9_3};
    HRESULT hr = D3D11CreateDevice(adapter.get(), adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                   D3D11_CREATE_DEVICE_BGRA_SUPPORT, fl, 5, D3D11_SDK_VERSION, d3d.put(), nullptr, nullptr);
    if (FAILED(hr))  // sin gráfica utilizable: WARP (por software)
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, fl, 5,
                               D3D11_SDK_VERSION, d3d.put(), nullptr, nullptr);
    HR(hr);
    HR(d3d.as(dxgi));
    Com<IDXGIAdapter> ad;
    if (SUCCEEDED(dxgi->GetAdapter(ad.put()))) {
        DXGI_ADAPTER_DESC d;
        ad->GetDesc(&d);
        adapterName = d.Description;
    }
    D2D1_FACTORY_OPTIONS opt{};
    HR(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &opt, (void**)d2f.put()));
    HR(d2f->CreateDevice(dxgi.get(), d2dev.put()));
    HR(DCompositionCreateDevice2(d2dev.get(), __uuidof(IDCompositionDesktopDevice), (void**)dcomp.put()));
    HR(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)dw.put()));
    Log("Gráficos listos con %s", ToUtf8(adapterName).c_str());
    return true;
}

void Gfx::Release() {
    dw.reset();
    dcomp.reset();
    d2dev.reset();
    d2f.reset();
    dxgi.reset();
    d3d.reset();
}

bool Gfx::Lost() const { return d3d && d3d->GetDeviceRemovedReason() != S_OK; }

void Gfx::Trim() {
    if (!d3d) return;
    if (d2dev) d2dev->ClearResources(0);  // la caché de Direct2D (texturas intermedias)
    Com<ID3D11DeviceContext> ctx;
    d3d->GetImmediateContext(ctx.put());
    if (ctx) {
        ctx->ClearState();
        ctx->Flush();
    }
    Com<IDXGIDevice3> d3;
    if (SUCCEEDED(d3d.as(d3))) d3->Trim();
}

void Gfx::WaitFrame() {
    using WaitFn = DWORD(WINAPI*)(UINT, const HANDLE*, DWORD);
    static WaitFn wait = [] {  // Windows 11; dcomp.dll ya está cargada
        HMODULE m = GetModuleHandleW(L"dcomp.dll");
        return m ? (WaitFn)(void*)GetProcAddress(m, "DCompositionWaitForCompositorClock") : nullptr;
    }();
    if (wait) wait(0, nullptr, 100);
    else DwmFlush();
}

void Gfx::Commit() {
    if (!dcomp) return;
    CheckDevice(dcomp->Commit(), "Commit");
    ++g_counters.commits;
}

bool Layer::Create(IDCompositionVisual2* parent, int w, int h, bool withEffect, IDCompositionSurfaceFactory* factory) {
    w_ = w;
    h_ = h;
    IDCompositionDesktopDevice* dev = g_gfx.dcomp.get();
    HR(dev->CreateVisual(visual_.put()));
    if (factory) HR(factory->CreateVirtualSurface(w, h, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED, surf_.put()));
    else HR(dev->CreateVirtualSurface(w, h, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED, surf_.put()));
    HR(visual_->SetContent(surf_.get()));
    if (withEffect) {
        HR(dev->CreateEffectGroup(effect_.put()));
        HR(visual_->SetEffect(effect_.get()));
    }
    HR(parent->AddVisual(visual_.get(), FALSE, nullptr));  // encima de las anteriores
    return true;
}

void Layer::Release() {
    effect_.reset();
    surf_.reset();
    visual_.reset();
}

ID2D1DeviceContext* Layer::Begin(RECT r) {
    r.left = std::max(0L, r.left);
    r.top = std::max(0L, r.top);
    r.right = std::min((LONG)w_, r.right);
    r.bottom = std::min((LONG)h_, r.bottom);
    if (!surf_ || r.right <= r.left || r.bottom <= r.top) return nullptr;
    POINT off{};
    if (!CheckDevice(surf_->BeginDraw(&r, __uuidof(ID2D1DeviceContext), (void**)&dc_, &off), "BeginDraw")) {
        dc_ = nullptr;
        return nullptr;
    }
    ++g_counters.draws;
    dc_->SetDpi(96, 96);
    dc_->SetTransform(D2D1::Matrix3x2F::Translation((float)(off.x - r.left), (float)(off.y - r.top)));
    dc_->PushAxisAlignedClip(D2D1::RectF((float)r.left, (float)r.top, (float)r.right, (float)r.bottom),
                             D2D1_ANTIALIAS_MODE_ALIASED);
    dc_->Clear(D2D1::ColorF(0, 0, 0, 0));
    return dc_;
}

void Layer::End() {
    if (!dc_) return;
    dc_->PopAxisAlignedClip();
    dc_->Release();
    dc_ = nullptr;
    CheckDevice(surf_->EndDraw(), "EndDraw");
}

void Layer::Trim() {
    if (surf_) surf_->Trim(nullptr, 0);
}

void Layer::SetOpacity(float o) {
    if (effect_) effect_->SetOpacity(o);
}

void Layer::AnimateOpacity(float from, double seconds) {
    if (!effect_) return;
    Com<IDCompositionAnimation> a;
    if (seconds <= 0 || FAILED(g_gfx.dcomp->CreateAnimation(a.put()))) {
        effect_->SetOpacity(0.f);
        return;
    }
    a->AddCubic(0, from, (float)(-from / seconds), 0, 0);
    a->End(seconds, 0);
    effect_->SetOpacity(a.get());
}

void Layer::Flash(double hold, double fade) {
    if (!effect_) return;
    Com<IDCompositionAnimation> a;
    if (FAILED(g_gfx.dcomp->CreateAnimation(a.put()))) {
        effect_->SetOpacity(1.f);
        return;
    }
    a->AddCubic(0, 1.f, 0, 0, 0);
    if (fade > 0) a->AddCubic(hold, 1.f, (float)(-1 / fade), 0, 0);
    a->End(hold + fade, 0);
    effect_->SetOpacity(a.get());
}

void Layer::Blink(double seconds) {
    if (!effect_) return;
    Com<IDCompositionAnimation> a;
    if (seconds <= 0 || FAILED(g_gfx.dcomp->CreateAnimation(a.put()))) {
        effect_->SetOpacity(0.f);
        return;
    }
    // Tres destellos: encendida y apagada a saltos (segmentos constantes).
    double step = seconds / 6;
    for (int i = 0; i < 6; ++i) a->AddCubic(step * i, i % 2 ? 0.f : 1.f, 0, 0, 0);
    a->End(seconds, 0);
    effect_->SetOpacity(a.get());
}
