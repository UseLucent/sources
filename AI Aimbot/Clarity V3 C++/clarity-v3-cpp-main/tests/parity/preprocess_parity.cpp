// Parity test: preprocess tensors.
//
// Frames are BGRA with an explicit stride now, and the de-alpha happens inside preprocess
// by channel offset. The oracle produced these by slicing its BGRA view, so the fast-path
// cases must match exactly; the letterbox cases get a 2/255 tolerance because the
// interpolation is a reimplementation of cv2.INTER_LINEAR.

#include "check.h"
#include "core/crypto.h"
#include "parity/fixture_io.h"
#include "payload/capture/capture.h"
#include "payload/inference/preprocess.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <string>
#include <vector>

namespace {
using nlohmann::json;
using clarity::fixture::load_text;
using clarity::payload::capture::Frame;

Frame make_frame(const json& c) {
    Frame f;
    f.width = c.at("width").get<int>();
    f.height = c.at("height").get<int>();
    f.stride = f.width * 4;
    f.bgra = clarity::core::crypto::from_hex(c.at("bgra_hex").get<std::string>());
    return f;
}

}  // namespace

int run();

int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    const auto f = json::parse(load_text("preprocess"));
    const int model_w = f.at("model_w").get<int>();
    const int model_h = f.at("model_h").get<int>();
    const std::size_t plane = static_cast<std::size_t>(model_w) * model_h;

    std::size_t worst_case = 0;
    double worst = 0.0;
    std::size_t fast_cases = 0;

    for (std::size_t i = 0; i < f.at("cases").size(); ++i) {
        const auto& c = f.at("cases")[i];
        const std::string mode = c.at("mode").get<std::string>();
        const bool fast = mode == "fast";
        if (fast) ++fast_cases;

        const Frame frame = make_frame(c);
        CHECK_EQ(frame.bgra.size(), static_cast<std::size_t>(frame.stride) * frame.height);

        std::vector<float> got(plane * 3, 0.0f);
        clarity::payload::inference::preprocess(frame, model_w, model_h, got.data());

        const auto want_bytes = clarity::core::crypto::from_hex(
            c.at("expected_hex").get<std::string>());
        CHECK_EQ(want_bytes.size(), plane * 3 * sizeof(float));
        if (want_bytes.size() != plane * 3 * sizeof(float)) continue;

        const auto* want = reinterpret_cast<const float*>(want_bytes.data());
        const double tolerance = fast ? 0.0 : (2.0 / 255.0);

        for (std::size_t k = 0; k < plane * 3; ++k) {
            const double d = std::abs(static_cast<double>(got[k]) - static_cast<double>(want[k]));
            if (d > worst) {
                worst = d;
                worst_case = i;
            }
            if (d > tolerance) {
                CHECK_MSG(false, "case " + std::to_string(i) + " (" + mode + ") element " +
                                     std::to_string(k) + ": " + std::to_string(got[k]) +
                                     " vs " + std::to_string(want[k]));
            }
        }
    }

    std::printf("  %zu cases (%zu fast), worst deviation %.3e at case %zu\n",
                f.at("cases").size(), fast_cases, worst, worst_case);

    // the fast path must be exact, not merely close
    CHECK_EQ(fast_cases, 12u);
    CHECK_MSG(worst <= (2.0 / 255.0), "worst deviation over tolerance");

    // planar order is R, G, B from a BGRA source: a hand-built frame proves the offsets
    {
        Frame frame;
        frame.width = 1;
        frame.height = 1;
        frame.stride = 4;
        // B=10, G=20, R=30, A=40
        frame.bgra = {10, 20, 30, 40};
        std::vector<float> out(3, -1.0f);
        clarity::payload::inference::preprocess(frame, 1, 1, out.data());
        CHECK_NEAR(out[0], 30.0f / 255.0f, 1e-7);   // R first
        CHECK_NEAR(out[1], 20.0f / 255.0f, 1e-7);   // G
        CHECK_NEAR(out[2], 10.0f / 255.0f, 1e-7);   // B
    }

    // degenerate inputs must not write out of bounds or crash
    {
        Frame empty;
        std::vector<float> out(12, 0.0f);
        clarity::payload::inference::preprocess(empty, 2, 2, out.data());
        CHECK_EQ(out.size(), 12u);
    }

    return clarity::check::finish("preprocess_parity");
}
