#pragma once
// Port of AimController (oracle main.py:1576-1615).
//
// Pure maths, no platform deps: the response curve, deadzone, micro-zone gain and
// smoothing filter that turn "how far off the target am I" into a mouse delta.
// Verified step-for-step against the oracle by tests/parity/aim_response_parity.cpp.

namespace clarity::aim {

// Mirror of the parameters the oracle reads out of Config each frame.
struct Params {
    double strength;        // separate regular/ADS values upstream
    double smoothing;       // config.smoothing / 100.0
    double deadzone_x;
    double deadzone_y;
    double micro_zone;
    double micro_gain;
    double response_curve;
};

struct Delta {
    double dx;
    double dy;
};

class Response {
public:
    // oracle main.py:1581-1611
    Delta compute(double target_x, double target_y,
                  double center_x, double center_y,
                  const Params& p);

    // oracle main.py:1613-1615 - also called whenever the target is lost, so the
    // filter cannot leave residual movement behind.
    void reset() {
        prev_x_ = 0.0;
        prev_y_ = 0.0;
    }

private:
    double prev_x_ = 0.0;  // oracle self._prev_x
    double prev_y_ = 0.0;  // oracle self._prev_y
};

}  // namespace clarity::aim
