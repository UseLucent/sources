#pragma once
// GDI frame source - the "mss" slot (PARITY row E9).
//
// The oracle's fallback backend is mss (oracle main.py:1159-1161, :1195-1201), which
// on Windows grabs a bbox with BitBlt(SRCCOPY) into a 32bpp top-down DIB and returns
// BGRA rows; the oracle slices [:, :, :3]. This source produces the same BGR result
// directly. Failures throw; Capture converts them into the oracle's
// "[Capture] Error" + None path (:1210-1212).

#include "payload/capture/capture.h"

namespace clarity::payload::capture {

class GdiSource final : public FrameSource {
public:
    GdiSource() = default;
    ~GdiSource() override = default;

    GdiSource(const GdiSource&) = delete;
    GdiSource& operator=(const GdiSource&) = delete;

    std::optional<Frame> grab(const Region& region) override;
    void release() override;
};

}  // namespace clarity::payload::capture
