// Transcription of AimController.compute - oracle source/main.py:1576-1615.
//
// Porting rules applied here (docs/DECISIONS.md D1):
//   * every line cites its oracle line
//   * doubles stay doubles (Python floats are f64); no float narrowing
//   * clamping and sign handling use the same semantics, not "equivalent" ones
//   * the early-out and the reset are part of the behaviour, not an optimisation

#include "payload/aim/response.h"

#include <algorithm>
#include <cmath>

namespace clarity::aim {
namespace {

// oracle main.py:1594-1598
inline double curve(double v, double response_curve) {
    if (response_curve == 1.0) {
        return v;
    }
    const double sign = (v >= 0.0) ? 1.0 : -1.0;
    return sign * std::pow(std::abs(v), response_curve);
}

}  // namespace

Delta Response::compute(double target_x, double target_y,
                        double center_x, double center_y,
                        const Params& p) {
    // oracle main.py:1583-1584
    const double x_err = target_x - center_x;
    const double y_err = target_y - center_y;

    // oracle main.py:1585-1586
    double x_adj = std::max(0.0, std::abs(x_err) - p.deadzone_x);
    double y_adj = std::max(0.0, std::abs(y_err) - p.deadzone_y);

    // oracle main.py:1587-1590: inside the deadzone on both axes -> hard zero and the
    // filter is cleared, so a stationary crosshair does not creep.
    if (x_adj <= 0.0 && y_adj <= 0.0) {
        prev_x_ = 0.0;
        prev_y_ = 0.0;
        return {0.0, 0.0};
    }

    // oracle main.py:1591-1592
    x_adj = std::copysign(x_adj, x_err);
    y_adj = std::copysign(y_adj, y_err);

    // oracle main.py:1600-1601
    const double x_resp = curve(x_adj, p.response_curve);
    const double y_resp = curve(y_adj, p.response_curve);

    // oracle main.py:1602-1603
    const double dist = std::hypot(x_err, y_err);
    const double gain = p.strength * (dist < p.micro_zone ? p.micro_gain : 1.0);

    // oracle main.py:1604-1605
    const double raw_x = x_resp * gain;
    const double raw_y = y_resp * gain;

    // oracle main.py:1606-1610
    const double beta = 1.0 - p.smoothing * 0.9;
    const double out_x = beta * raw_x + (1.0 - beta) * prev_x_;
    const double out_y = beta * raw_y + (1.0 - beta) * prev_y_;
    prev_x_ = out_x;
    prev_y_ = out_y;

    return {out_x, out_y};
}

}  // namespace clarity::aim
