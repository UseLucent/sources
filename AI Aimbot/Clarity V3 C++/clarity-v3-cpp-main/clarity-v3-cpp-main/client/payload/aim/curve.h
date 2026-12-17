#pragma once
// Curved aim path (R1, from docs/REFERENCE_NOTES.md; scheduled here by D15).
//
// The reference implementation walks a bezier through jittered midpoints and emits hundreds
// of points per engagement. Our loop emits one delta per frame, so the same character is
// produced differently: the per-frame delta gets a gaussian nudge on both axes plus a lateral
// bow that grows with distance and straightens as the crosshair closes. Near the target the
// motion is almost straight, which is what stops it feeling rubbery.
//
// Seeded, so a fixture can pin it exactly. Opt-in via `aim_path: curve`; `smooth` keeps the
// EMA path untouched.

#include "payload/aim/response.h"

#include <cstdint>
#include <random>

namespace clarity::aim {

class Curve {
public:
    void seed(std::uint64_t value);

    // dx/dy come from Response (already deadzoned/curved/scaled); `distance` is the raw
    // pixel error to the target, used only to fade the bow out.
    Delta step(double dx, double dy, double distance);

    void reset();

    // tuned in one place so the feel is adjustable without hunting constants
    static constexpr double kJitterPx = 0.55;   // endpoint nudge, both axes
    static constexpr double kBowFactor = 0.09;  // lateral offset per pixel of error
    static constexpr double kBowFadePx = 42.0;  // distance over which the bow fades out

private:
    double gaussian();
    double lateral();

    std::mt19937 rng_{0xC1A17u};
    bool have_spare_ = false;
    double spare_ = 0.0;
};

}  // namespace clarity::aim
