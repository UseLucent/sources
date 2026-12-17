// Detection-rate gate, pipeline only: a captured frame pool is looped through
// preprocess + inference + postprocess. Capture pacing is excluded because it is
// refresh-bound (~60 Hz) and would mask the pipeline.
//
// Compare against tools/py_detect_bench.py run back to back.

#include "check.h"
#include "payload/capture/capture.h"
#include "payload/detect/postprocess.h"
#include "payload/inference/session.h"

#include <chrono>
#include <cstdio>
#include <vector>

int run();

int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    const std::string model = "assets/models/fortnite-best.onnx";
    if (!std::filesystem::exists(model)) {
        std::printf("SKIP detect_rate: %s missing\n", model.c_str());
        return 0;
    }

    clarity::payload::inference::Options opts;
    opts.log = [](const std::string& s) { std::printf("  %s\n", s.c_str()); };

    clarity::payload::inference::Inference* inference = nullptr;
    try {
        inference = new clarity::payload::inference::Inference(model, 320, opts);
    } catch (const std::exception& e) {
        std::printf("SKIP detect_rate: session failed: %s\n", e.what());
        return 0;
    }

    clarity::payload::capture::Capture capture(inference->model_w(), "bettercam");
    if (capture.backend() != "bettercam") {
        std::printf("SKIP detect_rate: capture fell back to %s\n", capture.backend().c_str());
        return 0;
    }

    std::vector<clarity::payload::capture::Frame> pool;
    const auto pool_start = std::chrono::steady_clock::now();
    while (pool.size() < 24) {
        auto frame = capture.capture();
        if (frame) {
            pool.push_back(std::move(*frame));
            continue;
        }
        // no deadline here meant a stalled capture spun for ever
        const double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                                            pool_start)
                                  .count();
        if (waited > 5.0) break;
    }
    capture.close();
    if (pool.empty()) {
        std::printf("SKIP detect_rate: capture produced no frames in 5 s\n");
        return 0;
    }
    std::printf("c++: pool of %zu frames, provider %s\n", pool.size(),
                inference->active_provider().c_str());

    constexpr double kBudget = 3.0;
    int runs = 0;
    int detections = 0;

    const auto t0 = std::chrono::steady_clock::now();
    double elapsed = 0.0;
    while (elapsed < kBudget) {
        const auto& frame = pool[static_cast<std::size_t>(runs) % pool.size()];
        const auto out = inference->run(frame);
        if (out) {
            detections += static_cast<int>(clarity::payload::detect::postprocess_raw_yolo(
                out->data, out->rows(), out->cols(), 0.40, 0.45).size());
        }
        ++runs;
        elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    }

    const double rate = runs / elapsed;
    std::printf("c++: %.1f fps pipeline, %d detections, %dx%d\n", rate, detections,
                inference->model_w(), inference->model_h());
    delete inference;

    CHECK_MSG(rate > 0.0, "no frames processed");
    return clarity::check::finish("detect_rate");
}
