// Parity test: aim response against the Python oracle.
//
// Replays the recorded error sequence through the C++ port and compares every step.
// The oracle's params come from Config defaults, which the dumper embedded in the
// fixture note - see tools/oracle_dump.py::dump_aim_response.

#include "check.h"
#include "parity/fixture_io.h"
#include "payload/aim/response.h"

#include <cmath>

namespace {

// must match tools/oracle_dump.py::dump_aim_response (Config defaults)
constexpr double CENTER = 240.0;

clarity::aim::Params oracle_params() {
    return clarity::aim::Params{
        .strength = 0.50,        // Config.regular_strength
        .smoothing = 50 / 100.0, // Config.smoothing / 100.0
        .deadzone_x = 3.0,
        .deadzone_y = 3.0,
        .micro_zone = 8.0,
        .micro_gain = 0.25,
        .response_curve = 1.15,
    };
}

}  // namespace

int main() {
    using namespace clarity;

    const auto in_hdr = fixture::load_header("aim_response_in");
    const auto out_hdr = fixture::load_header("aim_response_out");
    const auto in = fixture::load_f64("aim_response_in");
    const auto expected = fixture::load_f64("aim_response_out");

    CHECK_EQ(in.size(), expected.size());
    CHECK_EQ(in_hdr.rows(), out_hdr.rows());

    if (in.size() != expected.size() || in.size() % 2 != 0) {
        return clarity::check::finish("aim_response_parity");
    }

    const auto params = oracle_params();
    aim::Response response;

    const double tol = out_hdr.tolerance > 0.0 ? out_hdr.tolerance : 1e-12;
    std::size_t worst_step = 0;
    double worst = 0.0;

    for (std::size_t i = 0; i + 1 < in.size(); i += 2) {
        const double x_err = in[i];
        const double y_err = in[i + 1];
        const auto got = response.compute(CENTER + x_err, CENTER + y_err,
                                          CENTER, CENTER, params);
        const double dx = std::abs(got.dx - expected[i]);
        const double dy = std::abs(got.dy - expected[i + 1]);
        const double d = dx > dy ? dx : dy;
        if (d > worst) {
            worst = d;
            worst_step = i / 2;
        }
        if (d > tol) {
            CHECK_MSG(false, "step " + std::to_string(i / 2) +
                                 " err(" + std::to_string(x_err) + "," + std::to_string(y_err) +
                                 ") got(" + std::to_string(got.dx) + "," + std::to_string(got.dy) +
                                 ") want(" + std::to_string(expected[i]) + "," +
                                 std::to_string(expected[i + 1]) + ")");
        }
    }

    std::printf("  %zu steps, worst deviation %.3e at step %zu (tol %.1e)\n",
                in.size() / 2, worst, worst_step, tol);

    // deadzone-only sample after reset must be exactly zero
    {
        const auto reset_expected = fixture::load_f64("aim_reset");
        aim::Response r;
        (void)r.compute(400.0, 100.0, CENTER, CENTER, params);
        r.reset();
        const auto got = r.compute(CENTER + 1.0, CENTER + 1.0, CENTER, CENTER, params);
        CHECK_EQ(reset_expected.size(), 2u);
        CHECK_NEAR(got.dx, reset_expected[0], 1e-12);
        CHECK_NEAR(got.dy, reset_expected[1], 1e-12);
    }

    CHECK_MSG(worst <= tol, "worst deviation exceeds fixture tolerance");
    CHECK(fixture::load_header("aim_response_in").oracle_commit != "");

    return clarity::check::finish("aim_response_parity");
}
