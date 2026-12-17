#include "payload/capture/gdi.h"

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>

namespace clarity::payload::capture {
namespace {

[[noreturn]] void gdi_fail(const char* what) {
    throw std::runtime_error(std::string("mss/gdi: ") + what + " failed (err=" +
                             std::to_string(GetLastError()) + ")");
}

}  // namespace

// oracle main.py:1195-1201 - mss grab of {left, top, width: right-left,
// height: bottom-top}; None becomes nullopt (handled by the caller), exceptions
// propagate to Capture's "[Capture] Error" handler.
std::optional<Frame> GdiSource::grab(const Region& region) {
    const int w = region.width();
    const int h = region.height();
    if (w <= 0 || h <= 0) {
        // mss raises on an empty bbox; the oracle catches and returns None
        gdi_fail("empty region");
    }

    HDC src_dc = GetDC(nullptr);
    if (!src_dc) gdi_fail("GetDC");
    HDC mem_dc = CreateCompatibleDC(src_dc);
    if (!mem_dc) {
        ReleaseDC(nullptr, src_dc);
        gdi_fail("CreateCompatibleDC");
    }

    // 32bpp top-down DIB (negative biHeight), exactly mss's setup
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(mem_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib || !bits) {
        if (dib) DeleteObject(dib);
        DeleteDC(mem_dc);
        ReleaseDC(nullptr, src_dc);
        gdi_fail("CreateDIBSection");
    }

    HGDIOBJ old = SelectObject(mem_dc, dib);
    BOOL ok = BitBlt(mem_dc, 0, 0, w, h, src_dc, region.left, region.top, SRCCOPY);
    // read the error NOW: the cleanup calls below would clobber GetLastError()
    const DWORD bitblt_error = ok ? 0 : GetLastError();

    Frame frame;
    if (ok) {
        frame.width = w;
        frame.height = h;
        frame.stride = w * 4;
        frame.bgra.resize(static_cast<std::size_t>(frame.stride) * h);
        const auto* rows = static_cast<const std::uint8_t*>(bits);
        for (int y = 0; y < h; ++y) {
            std::memcpy(frame.bgra.data() + static_cast<std::size_t>(y) * frame.stride,
                        rows + static_cast<std::size_t>(y) * frame.stride,
                        static_cast<std::size_t>(frame.stride));
        }
    }

    SelectObject(mem_dc, old);
    DeleteObject(dib);
    DeleteDC(mem_dc);
    ReleaseDC(nullptr, src_dc);

    if (!ok) {
        throw std::runtime_error("mss/gdi: BitBlt failed (err=" +
                                 std::to_string(bitblt_error) + ")");
    }
    return frame;
}

// oracle close(): mss .close() (:1226-1227) - mss holds no long-lived GDI handles
// here (DCs are per-grab), so nothing to free.
void GdiSource::release() {}

}  // namespace clarity::payload::capture
