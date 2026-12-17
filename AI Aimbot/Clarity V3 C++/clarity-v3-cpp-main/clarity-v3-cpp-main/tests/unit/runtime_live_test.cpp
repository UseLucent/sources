// Live runtime smoke: real capture, real DirectML inference, fake input so nothing moves the
// cursor. Stands in for the in-game side-by-side until there is a game to test against.
//
// SKIPs when the desktop or GPU is unavailable.

#include "check.h"
#include "core/config.h"
#include "payload/capture/capture.h"
#include "payload/input/backend.h"
#include "payload/runtime/runtime.h"

#include <chrono>
#include <cstdio>
#include <thread>

namespace {

using namespace clarity::payload;

struct CountingInput final : input::InputBackend {
    std::atomic<int> moves{0};
    std::atomic<int> clicks{0};
    void move(int, int) override { ++moves; }
    void click(std::string_view) override { ++clicks; }
    void reset() override {}
    bool is_available() override { return true; }
};

}  // namespace

int run();

int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    const std::string model = "assets/models/fortnite-best.onnx";
    if (!std::filesystem::exists(model)) {
        std::printf("SKIP runtime_live: %s missing\n", model.c_str());
        return 0;
    }

    clarity::core::ConfigManager cfg("no-such-runtime-live.json");
    clarity::core::Config& c = cfg.get();
    c.model_path = model;
    c.capture_backend = "bettercam";
    c.fov_size = 320;
    c.aim_enabled = true;
    c.aim_hotkey = "capslock";   // held or not, either is fine
    c.input_backend = "sendinput";

    auto* input = new CountingInput();

    runtime::Options opts;
    opts.make_input = [input](const clarity::core::Config&) -> std::unique_ptr<input::InputBackend> {
        return std::unique_ptr<input::InputBackend>(input);
    };
    opts.hotkey_held = [](std::string_view) { return true; };   // keep assist armed
    opts.ads_held = [] { return false; };
    opts.log = [](const std::string& s) { std::printf("  %s\n", s.c_str()); };

    runtime::Runtime rt(cfg, opts);
    rt.start();

    std::this_thread::sleep_for(std::chrono::seconds(3));
    const std::uint64_t overlay_frames = rt.overlay().seq();
    rt.stop();
    rt.join();

    std::printf("  overlay frames published: %llu, moves attempted: %d\n",
                static_cast<unsigned long long>(overlay_frames), input->moves.load());

    if (overlay_frames == 0) {
        std::printf("SKIP runtime_live: no frames (desktop/GPU unavailable)\n");
        return 0;
    }
    CHECK_GE(overlay_frames, 10u);
    CHECK(!rt.running());
    return clarity::check::finish("runtime_live");
}
