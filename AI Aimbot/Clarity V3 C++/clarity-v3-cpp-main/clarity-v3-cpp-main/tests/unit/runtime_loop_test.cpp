// Runtime loop behaviour with everything behind seams: no GPU, no desktop, no device.
//
// Drives the loop frame by frame and asserts what actually leaves it: emitted input, click
// gating, ADS/FOV selection, own-player filtering and the overlay channel. Oracle line
// references live in runtime.cpp.

#include "check.h"
#include "core/config.h"
#include "payload/capture/capture.h"
#include "payload/inference/session.h"
#include "payload/input/backend.h"
#include "payload/runtime/runtime.h"

#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace clarity::payload;
using clarity::core::ConfigManager;

struct Observed {
    std::vector<std::pair<int, int>> moves;
    int clicks = 0;
};

struct FakeInput final : input::InputBackend {
    Observed* o;
    explicit FakeInput(Observed* observed) : o(observed) {}
    void move(int dx, int dy) override { o->moves.emplace_back(dx, dy); }
    void click(std::string_view) override { ++o->clicks; }
    void reset() override {}
    bool is_available() override { return true; }
};

struct FakeCapture final : capture::FrameSource {
    std::optional<capture::Frame> grab(const capture::Region& region) override {
        capture::Frame f;
        f.width = region.width();
        f.height = region.height();
        f.stride = f.width * 4;
        f.bgra.assign(static_cast<std::size_t>(f.stride) * f.height, 0x20);
        return f;
    }
    void release() override {}
};

struct FakeInference final : inference::Inference {
    std::vector<inference::Outputs> script;
    std::size_t next = 0;

    int model_w() const override { return 320; }
    int model_h() const override { return 320; }
    std::string active_provider() const override { return "test"; }

    std::optional<inference::Outputs> run(const capture::Frame&) override {
        if (script.empty()) return std::nullopt;
        auto out = script[next % script.size()];
        ++next;
        return out;
    }
};

struct Harness {
    ConfigManager cfg{"no-such-runtime-config.json"};
    Observed obs;
    FakeInference* fake = nullptr;
    std::unique_ptr<FakeInference> owned = std::make_unique<FakeInference>();
    std::vector<std::string> logs;
    bool hotkey = true;
    bool ads = false;

    Harness() { fake = owned.get(); }

    runtime::Options options() {
        runtime::Options o;
        o.inline_capture = true;
        o.make_capture = [] {
            capture::Capture::Options copts;
            copts.screen_size = [] { return std::pair<int, int>{1920, 1080}; };
            copts.mss = []() -> std::unique_ptr<capture::FrameSource> {
                return std::make_unique<FakeCapture>();
            };
            return std::make_unique<capture::Capture>(320, "mss", copts);
        };
        o.make_inference = [this]() -> std::unique_ptr<inference::Inference> {
            return std::move(owned);
        };
        o.make_input = [this](const clarity::core::Config&) -> std::unique_ptr<input::InputBackend> {
            return std::make_unique<FakeInput>(&obs);
        };
        o.hotkey_held = [this](std::string_view) { return hotkey; };
        o.ads_held = [this] { return ads; };
        o.log = [this](const std::string& s) { logs.push_back(s); };
        return o;
    }

    // one centred box, `dy` pixels below centre, high confidence
    void script_box(int dy, float conf = 0.9f) {
        inference::Outputs out;
        out.shape = {1, 1, 6};
        out.data = {150.0f, static_cast<float>(160 + dy), 170.0f, static_cast<float>(220 + dy),
                    conf, 0.0f};
        fake->script.push_back(out);
    }

    void baseline() {
        clarity::core::Config& c = cfg.get();
        c.aim_enabled = true;
        c.trigger_enabled = false;
        c.regular_fov = 200;
        c.ads_fov = 200;
        c.deadzone_x = 0;
        c.deadzone_y = 0;
        c.smoothing = 1;
        c.regular_strength = 1.0;
        c.micro_gain = 1.0;
        c.micro_zone = 0;
        c.response_curve = 1.0;
        c.aim_bone = "custom";
        c.custom_offset = 0.5;
        c.fov_size = 320;
    }
};

}  // namespace

int run();

int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    // --- curve: deterministic for a seed, bowed off-axis, diverges across seeds ---
    {
        clarity::aim::Curve a;
        clarity::aim::Curve b;
        clarity::aim::Curve c;
        a.seed(7);
        b.seed(7);
        c.seed(8);
        const auto da = a.step(10.0, 0.0, 30.0);
        const auto db = b.step(10.0, 0.0, 30.0);
        const auto dc = c.step(10.0, 0.0, 30.0);
        CHECK_EQ(da.dx, db.dx);
        CHECK_EQ(da.dy, db.dy);
        CHECK(da.dx != 10.0);
        CHECK(da.dy != 0.0);
        CHECK(dc.dx != da.dx || dc.dy != da.dy);
    }

    // --- start/stop/start without join does not terminate ------------------------
    {
        Harness h;
        h.baseline();
        h.script_box(0);

        runtime::Runtime rt(h.cfg, h.options());
        rt.start();
        rt.stop();
        // deliberately no join() here: assigning to a joinable thread terminates
        rt.start();
        rt.stop();
        rt.join();
        CHECK(!rt.running());
    }

    // --- a target in range produces a move and an overlay frame -------------------
    {
        Harness h;
        h.baseline();
        h.script_box(0);

        runtime::Runtime rt(h.cfg, h.options());
        rt.prepare();
        CHECK(rt.tick());
        CHECK(!h.obs.moves.empty());
        CHECK(!h.logs.empty());       // the model-shape log fires on the first frame

        runtime::OverlayFrame frame;
        std::uint64_t seq = 0;
        CHECK(rt.overlay().snapshot(frame, seq));
        CHECK_EQ(frame.detections.size(), 1u);
        CHECK_EQ(frame.target, 0u);   // the locked index is published
        CHECK_EQ(frame.region.width(), 320);
    }

    // --- a target outside the FOV moves nothing ----------------------------------
    {
        Harness h;
        h.baseline();
        h.cfg.get().regular_fov = 20;    // centre box, but radius 10px
        h.script_box(60);                // 60px below centre

        runtime::Runtime rt(h.cfg, h.options());
        rt.prepare();
        CHECK(rt.tick());
        CHECK(h.obs.moves.empty());
    }

    // --- aim disabled: no move ---------------------------------------------------
    {
        Harness h;
        h.baseline();
        h.cfg.get().aim_enabled = false;
        h.script_box(0);
        runtime::Runtime rt(h.cfg, h.options());
        rt.prepare();
        CHECK(rt.tick());
        CHECK(h.obs.moves.empty());
    }

    // --- aim hotkey released: no move -------------------------------------------
    {
        Harness h;
        h.baseline();
        h.hotkey = false;
        h.script_box(0);
        runtime::Runtime rt(h.cfg, h.options());
        rt.prepare();
        CHECK(rt.tick());
        CHECK(h.obs.moves.empty());
    }

    // --- ADS selects the ads FOV -------------------------------------------------
    {
        Harness h;
        h.baseline();
        h.cfg.get().regular_fov = 20;    // would reject
        h.cfg.get().ads_fov = 200;       // accepts
        h.ads = true;
        h.script_box(60);
        runtime::Runtime rt(h.cfg, h.options());
        rt.prepare();
        CHECK(rt.tick());
        CHECK(!h.obs.moves.empty());
    }

    // --- own-player filter drops left-hand detections while not ADS ---------------
    {
        Harness h;
        h.baseline();
        h.cfg.get().ignore_own_player = true;
        // box hugging the left edge
        inference::Outputs left;
        left.shape = {1, 1, 6};
        left.data = {0.0f, 140.0f, 40.0f, 220.0f, 0.9f, 0.0f};
        h.fake->script.push_back(left);

        runtime::Runtime rt(h.cfg, h.options());
        rt.prepare();
        CHECK(rt.tick());
        runtime::OverlayFrame frame;
        std::uint64_t seq = 0;
        CHECK(rt.overlay().snapshot(frame, seq));
        CHECK_EQ(frame.detections.size(), 0u);

        // and it is kept while ADS
        Harness h2;
        h2.baseline();
        h2.cfg.get().ignore_own_player = true;
        h2.ads = true;
        h2.fake->script.push_back(left);
        runtime::Runtime rt2(h2.cfg, h2.options());
        rt2.prepare();
        CHECK(rt2.tick());
        runtime::OverlayFrame frame2;
        std::uint64_t seq2 = 0;
        CHECK(rt2.overlay().snapshot(frame2, seq2));
        CHECK_EQ(frame2.detections.size(), 1u);
    }

    // --- triggerbot fires once the crosshair is inside the box -------------------
    {
        Harness h;
        h.baseline();
        h.cfg.get().aim_enabled = false;    // isolate the click path
        h.cfg.get().trigger_enabled = true;
        h.cfg.get().trigger_settle_ms = 0;
        h.script_box(-60);                  // box around the crosshair vertically? no:
        // box is 150..170 x 160..220; centre is 160,160 -> point (160,160) is inside
        runtime::Runtime rt(h.cfg, h.options());
        rt.prepare();
        CHECK(rt.tick());                   // arms
        CHECK_EQ(h.obs.clicks, 0);
        CHECK(rt.tick());                   // settle 0 -> fires
        CHECK_GE(h.obs.clicks, 1);
    }

    // --- no detections: the loop still publishes an empty overlay ----------------
    {
        Harness h;
        h.baseline();
        inference::Outputs empty;
        empty.shape = {1, 0, 6};
        h.fake->script.push_back(empty);
        runtime::Runtime rt(h.cfg, h.options());
        rt.prepare();
        CHECK(rt.tick());
        runtime::OverlayFrame frame;
        std::uint64_t seq = 0;
        CHECK(rt.overlay().snapshot(frame, seq));
        CHECK_EQ(frame.detections.size(), 0u);
        CHECK_EQ(frame.target, static_cast<std::size_t>(-1));
    }

    return clarity::check::finish("runtime_loop");
}
