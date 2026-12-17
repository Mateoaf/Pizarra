#include "app/capture.h"

#include <algorithm>
#include <cstring>

bool DesktopCapture::Init(HMONITOR monitor) {
    Release();
    monitor_ = monitor;
    Com<IDXGIFactory1> f;
    HR(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)f.put()));
    for (UINT i = 0;; ++i) {
        Com<IDXGIAdapter1> a;
        if (f->EnumAdapters1(i, a.put()) == DXGI_ERROR_NOT_FOUND) break;
        for (UINT j = 0;; ++j) {
            Com<IDXGIOutput> o;
            if (a->EnumOutputs(j, o.put()) == DXGI_ERROR_NOT_FOUND) break;
            DXGI_OUTPUT_DESC od;
            o->GetDesc(&od);
            if (od.Monitor != monitor) continue;
            DXGI_ADAPTER_DESC1 ad;
            a->GetDesc1(&ad);
            adapter_ = ad.Description;
            HR(D3D11CreateDevice(a.get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, dev_.put(),
                                 nullptr, ctx_.put()));
            Com<IDXGIOutput1> o1;
            HR(o.as(o1));
            HR(o1->DuplicateOutput(dev_.get(), dup_.put()));
            DXGI_OUTDUPL_DESC dd;
            dup_->GetDesc(&dd);
            w_ = dd.ModeDesc.Width;
            h_ = dd.ModeDesc.Height;
            D3D11_TEXTURE2D_DESC td{};
            td.Width = w_;
            td.Height = h_;
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_STAGING;
            td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            HR(dev_->CreateTexture2D(&td, nullptr, staging_.put()));
            px_.assign((size_t)w_ * h_, 0);
            return true;
        }
    }
    Log("Captura: no se encontró la salida DXGI del monitor");
    return false;
}

void DesktopCapture::Release() {
    dup_.reset();
    staging_.reset();
    ctx_.reset();
    dev_.reset();
    have_ = false;
}

bool DesktopCapture::Grab(DWORD ms, const std::function<void()>& pump, const std::function<void()>& onFrame) {
    if (!dup_ && !Init(monitor_)) return false;
    ULONGLONG end = GetTickCount64() + ms;
    bool got = false;
    for (;;) {
        if (pump) pump();
        ULONGLONG now = GetTickCount64();
        if (now >= end) break;
        DXGI_OUTDUPL_FRAME_INFO fi;
        Com<IDXGIResource> res;
        HRESULT hr = dup_->AcquireNextFrame((UINT)std::min<ULONGLONG>(end - now, 15), &fi, res.put());
        if (hr == DXGI_ERROR_WAIT_TIMEOUT) continue;
        if (hr == DXGI_ERROR_ACCESS_LOST) {
            if (!Init(monitor_)) return false;
            continue;
        }
        if (FAILED(hr)) {
            Log("Captura: AcquireNextFrame 0x%08lX", (unsigned long)hr);
            return false;
        }
        if (fi.LastPresentTime.QuadPart != 0 || !have_) {
            Com<ID3D11Texture2D> tex;
            if (SUCCEEDED(res.as(tex))) {
                ctx_->CopyResource(staging_.get(), tex.get());
                D3D11_MAPPED_SUBRESOURCE mp;
                if (SUCCEEDED(ctx_->Map(staging_.get(), 0, D3D11_MAP_READ, 0, &mp))) {
                    for (int y = 0; y < h_; ++y)
                        memcpy(&px_[(size_t)y * w_], (BYTE*)mp.pData + (size_t)y * mp.RowPitch, (size_t)w_ * 4);
                    ctx_->Unmap(staging_.get(), 0);
                    have_ = got = true;
                    if (onFrame) onFrame();
                }
            }
        }
        dup_->ReleaseFrame();
    }
    return got || have_;
}
