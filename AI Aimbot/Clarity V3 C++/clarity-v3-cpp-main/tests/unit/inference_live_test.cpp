// Live inference smoke test: decrypt a shipped model, open a session on the real GPU,
// warm it and run one frame.
//
// Machine-dependent (needs DirectML and a GPU), so it SKIPs rather than failing when the
// environment cannot do it; the parity fixtures carry the logic coverage.

#include "check.h"
#include "core/model_crypto.h"
#include "payload/capture/capture.h"
#include "payload/detect/postprocess.h"
#include "payload/inference/session.h"

#include <chrono>
#include <cstdio>
#include <string>

namespace {

std::string g_log;

const char* kModel = "assets/models/fortnite-best.onnx";

}  // namespace

int run();

int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    if (!std::filesystem::exists(kModel)) {
        std::printf("SKIP inference_live: %s missing\n", kModel);
        return 0;
    }

    clarity::payload::inference::Options opts;
    opts.log = [](const std::string& s) {
        g_log += s + "\n";
        std::printf("  %s\n", s.c_str());
    };
    opts.on_cpu_fallback = [] { std::printf("  (cpu fallback alert)\n"); };

    clarity::payload::inference::Inference* inference = nullptr;
    try {
        inference = new clarity::payload::inference::Inference(kModel, 480, opts);
    } catch (const std::exception& e) {
        std::printf("SKIP inference_live: session failed: %s\n", e.what());
        return 0;
    }

    CHECK_EQ(inference->active_provider(), std::string("DmlExecutionProvider"));
    CHECK(inference->model_w() > 0);
    CHECK(inference->model_h() > 0);

    // one frame at the model size, so the fast preprocess path runs
    clarity::payload::capture::Frame frame;
    frame.width = inference->model_w();
    frame.height = inference->model_h();
    frame.stride = frame.width * 4;
    frame.bgra.assign(static_cast<std::size_t>(frame.stride) * frame.height, 0x40);

    const auto t0 = std::chrono::steady_clock::now();
    const auto out = inference->run(frame);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - t0)
                        .count();
    std::printf("  inference: %lld ms, input %dx%d\n", static_cast<long long>(ms),
                inference->model_w(), inference->model_h());

    CHECK(out.has_value());
    if (out) {
        CHECK(!out->shape.empty());
        CHECK(out->data.size() > 0);
        // whatever the layout, the dispatcher must classify it (unknown shapes are allowed
        // for a model we did not train - the point is that it does not crash)
        const auto layout = clarity::payload::detect::classify_shape(
            out->rows(), out->cols(), out->three_dim());
        std::printf("  output shape:");
        for (auto d : out->shape) std::printf(" %lld", static_cast<long long>(d));
        std::printf(" -> layout %d, %zu values\n", static_cast<int>(layout), out->data.size());
    }

    delete inference;
    return clarity::check::finish("inference_live");
}
