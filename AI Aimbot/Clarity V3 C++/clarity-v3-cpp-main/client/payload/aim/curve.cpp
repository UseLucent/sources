#include "payload/aim/curve.h"

#include <algorithm>
#include <cmath>

namespace clarity::aim {
namespace {

constexpr double kTwoPi = 6.283185307179586;

}  // namespace

void Curve::seed(std::uint64_t value) {
    rng_.seed(static_cast<std::mt19937::result_type>(value));
    have_spare_ = false;
    spare_ = 0.0;
}

void Curve::reset() { have_spare_ = false; }

// Box-Muller, unit normal
double Curve::gaussian() {
    if (have_spare_) {
        have_spare_ = false;
        return spare_;
    }
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    const double u1 = std::max(unit(rng_), 1e-12);
    const double u2 = unit(rng_);
    const double r = std::sqrt(-2.0 * std::log(u1));
    spare_ = r * std::sin(kTwoPi * u2);
    have_spare_ = true;
    return r * std::cos(kTwoPi * u2);
}

// Perpendicular offset, scaled so it fades to nothing at the crosshair.
double Curve::lateral() {
    // -1..1 from a uniform draw, so the bow is always one sign this frame
    std::uniform_real_distribution<double> unit(-1.0, 1.0);
    return unit(rng_);
}

Delta Curve::step(double dx, double dy, double distance) {
    const double bow_scale = kBowFactor * std::min(distance, kBowFadePx);
    const double bow = lateral() * bow_scale;

    // unit perpendicular of the travel direction
    const double len = std::hypot(dx, dy);
    double nx = 0.0;
    double ny = 0.0;
    if (len > 1e-6) {
        nx = -dy / len;
        ny = dx / len;
    }

    return Delta{
        dx + nx * bow + gaussian() * kJitterPx,
        dy + ny * bow + gaussian() * kJitterPx,
    };
}

}  // namespace clarity::aim
