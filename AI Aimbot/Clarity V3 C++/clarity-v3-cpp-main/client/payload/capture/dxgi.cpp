#include "payload/capture/dxgi.h"

#include <windows.h>

#include <dxgi1_2.h>   // pulls in dxgi.h; must precede d3d11.h
#include <d3d11.h>

#include <wrl/client.h>

#include <cstdint>
#include <cstring>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <utility>

namespace clarity::payload::capture {
namespace {

using Microsoft::WRL::ComPtr;

std::string hr_message(const char* what, HRESULT hr) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), " (hr=0x%08lX)", static_cast<unsigned long>(hr));
    return std::string(what) + " failed" + buf;
}

}  // namespace

struct DxsiSource::Impl {
    ComPtr<IDXGIFactory1> factory;
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<IDXGIOutput> output;
    ComPtr<IDXGIOutput1> output1;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGIOutputDuplication> dup;
    DXGI_OUTPUT_DESC output_desc{};
    ComPtr<ID3D11Texture2D> staging;
    int staging_w = 0;
    int staging_h = 0;

    ~Impl() { release_dup(); }

    void release_dup() {
        if (context) context->ClearState();
        dup.Reset();
        staging.Reset();
        staging_w = staging_h = 0;
    }

    void release_all() {
        release_dup();
        context.Reset();
        device.Reset();
        output1.Reset();
        output.Reset();
        adapter.Reset();
        factory.Reset();
    }

    // bettercam.create(output_idx=0, output_color="BGR") (oracle main.py:1165):
    // adapter 0, output 0, BGRA desktop image cropped to BGR on copy.
    void init() {
        release_all();
        HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()));
        if (FAILED(hr)) throw std::runtime_error(hr_message("CreateDXGIFactory1", hr));
        hr = factory->EnumAdapters1(0, adapter.GetAddressOf());
        if (FAILED(hr)) throw std::runtime_error(hr_message("EnumAdapters1(0)", hr));
        hr = adapter->EnumOutputs(0, output.GetAddressOf());
        if (FAILED(hr)) throw std::runtime_error(hr_message("EnumOutputs(0)", hr));
        hr = output->GetDesc(&output_desc);
        if (FAILED(hr)) throw std::runtime_error(hr_message("IDXGIOutput::GetDesc", hr));
        hr = output.As(&output1);
        if (FAILED(hr)) throw std::runtime_error(hr_message("QueryInterface(IDXGIOutput1)", hr));
        hr = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                               D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                               D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                               context.GetAddressOf());
        if (FAILED(hr)) throw std::runtime_error(hr_message("D3D11CreateDevice", hr));
        hr = output1->DuplicateOutput(device.Get(), dup.GetAddressOf());
        if (FAILED(hr)) throw std::runtime_error(hr_message("DuplicateOutput", hr));
    }

    void ensure_dup() {
        if (!dup) init();
    }

    // recreate the duplication after a mode change / device loss, like bettercam
    void reinit_after_loss() {
        release_dup();
        init();
    }

    void ensure_staging(int w, int h) {
        if (staging && staging_w == w && staging_h == h) return;
        staging.Reset();
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(w);
        desc.Height = static_cast<UINT>(h);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        HRESULT hr = device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf());
        if (FAILED(hr)) throw std::runtime_error(hr_message("CreateTexture2D(staging)", hr));
        staging_w = w;
        staging_h = h;
    }
};

DxsiSource::DxsiSource() : impl_(std::make_unique<Impl>()) {}

DxsiSource::~DxsiSource() = default;

// oracle main.py:1202-1209 - bettercam's one-shot grab: a BGR frame for the region,
// or None if the frame hasn't changed since the last grab.
std::optional<Frame> DxsiSource::grab(const Region& region) {
    impl_->ensure_dup();

    for (int attempt = 0; attempt < 2; ++attempt) {
        ComPtr<IDXGIResource> resource;
        DXGI_OUTDUPL_FRAME_INFO info{};
        // 1 ms wait: no new frame -> nullopt, which is the oracle's "returns None if the
        // frame hasn't changed" (:1203-1205). A 0 ms timeout does the same but re-enters
        // COM ~100k times a second; 1 ms keeps the same output with a fraction of the
        // calls, and the worker paces the publish rate regardless.
        HRESULT hr = impl_->dup->AcquireNextFrame(1, &info, resource.GetAddressOf());
        if (hr == DXGI_ERROR_WAIT_TIMEOUT) return std::nullopt;
        if (hr == DXGI_ERROR_ACCESS_LOST || hr == DXGI_ERROR_DEVICE_REMOVED ||
            hr == DXGI_ERROR_DEVICE_RESET) {
            impl_->reinit_after_loss();   // bettercam reinit behaviour
            continue;
        }
        if (FAILED(hr)) throw std::runtime_error(hr_message("AcquireNextFrame", hr));

        ComPtr<ID3D11Texture2D> tex;
        hr = resource.As(&tex);
        if (FAILED(hr)) {
            impl_->dup->ReleaseFrame();
            throw std::runtime_error(hr_message("QueryInterface(ID3D11Texture2D)", hr));
        }

        // bettercam maps the caller's desktop-region rect onto the duplicated
        // output; translate by the output's desktop origin (the oracle model
        // assumes the primary display, adapter 0 / output 0)
        const int ox = impl_->output_desc.DesktopCoordinates.left;
        const int oy = impl_->output_desc.DesktopCoordinates.top;
        const DXGI_OUTPUT_DESC& od = impl_->output_desc;
        const int out_w = od.DesktopCoordinates.right - od.DesktopCoordinates.left;
        const int out_h = od.DesktopCoordinates.bottom - od.DesktopCoordinates.top;
        int bx = region.left - ox;
        int by = region.top - oy;
        int bw = region.width();
        int bh = region.height();
        // clamp into the duplicated surface so CopySubresourceRegion stays in range
        if (bx < 0) { bw += bx; bx = 0; }
        if (by < 0) { bh += by; by = 0; }
        if (bx + bw > out_w) bw = out_w - bx;
        if (by + bh > out_h) bh = out_h - by;
        if (bw <= 0 || bh <= 0) {
            impl_->dup->ReleaseFrame();
            return std::nullopt;
        }

        impl_->ensure_staging(bw, bh);
        D3D11_BOX box;
        box.left = static_cast<UINT>(bx);
        box.top = static_cast<UINT>(by);
        box.right = static_cast<UINT>(bx + bw);
        box.bottom = static_cast<UINT>(by + bh);
        box.front = 0;
        box.back = 1;
        impl_->context->CopySubresourceRegion(impl_->staging.Get(), 0, 0, 0, 0,
                                              tex.Get(), 0, &box);
        impl_->dup->ReleaseFrame();

        D3D11_MAPPED_SUBRESOURCE map{};
        hr = impl_->context->Map(impl_->staging.Get(), 0, D3D11_MAP_READ, 0, &map);
        if (FAILED(hr)) throw std::runtime_error(hr_message("Map(staging)", hr));

        Frame frame;
        frame.width = bw;
        frame.height = bh;
        frame.stride = bw * 4;
        frame.bgra.resize(static_cast<std::size_t>(frame.stride) * bh);
        for (int y = 0; y < bh; ++y) {
            const auto* src = static_cast<const std::uint8_t*>(map.pData) +
                              static_cast<std::size_t>(y) * map.RowPitch;
            std::memcpy(frame.bgra.data() + static_cast<std::size_t>(y) * frame.stride,
                        src, static_cast<std::size_t>(frame.stride));
        }
        impl_->context->Unmap(impl_->staging.Get(), 0);
        return frame;
    }
    // reinit did not stick on this call; the worker retries (oracle :1259-1263)
    return std::nullopt;
}

// oracle close(): bettercam .release() (:1224-1225)
void DxsiSource::release() {
    impl_->release_all();
}

}  // namespace clarity::payload::capture
