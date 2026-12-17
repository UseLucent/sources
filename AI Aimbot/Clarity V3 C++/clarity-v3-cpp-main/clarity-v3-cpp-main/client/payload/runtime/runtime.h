#pragma once
// Port of RuntimeThread._run_impl (oracle main.py:2242-2522).
//
// The loop that joins everything: capture thread -> inference -> suppression -> target lock
// -> aim -> input -> click -> overlay/preview. Deliberately shaped like the oracle so the
// per-frame order and every early-out can be compared line by line.
//
// Everything platform-ish (capture, inference, input, clock, sleep) sits behind Options so
// the loop can be driven deterministically in tests without a GPU, a desktop or a device.

#include "core/config.h"
#include "core/keycodes.h"
#include "core/timing.h"
#include "payload/aim/autofire.h"
#include "payload/aim/curve.h"
#include "payload/aim/response.h"
#include "payload/capture/capture.h"
#include "payload/capture/worker.h"
#include "payload/detect/track.h"
#include "payload/inference/session.h"
#include "payload/input/backend.h"
#include "payload/runtime/channels.h"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace clarity::payload::runtime {

struct Options {
    // factories; every default matches the oracle's construction sites
    std::function<std::unique_ptr<capture::Capture>()> make_capture;
    std::function<std::unique_ptr<inference::Inference>()> make_inference;
    std::function<std::unique_ptr<input::InputBackend>(const core::Config&)> make_input;
    std::function<bool(std::string_view)> hotkey_held;   // oracle hotkey_held()
    std::function<bool()> ads_held;                      // oracle mouse_held("right")
    std::function<void(const std::string&)> log;
    // test seam: pull a frame inline instead of waiting on the worker thread
    bool inline_capture = false;
};

class Runtime {
public:
    Runtime(core::ConfigManager& cfg, Options options);
    ~Runtime();

    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;

    void prepare();   // initialise components without starting the thread (tests)
    void start();     // oracle toggle_running(True)
    void stop();      // oracle toggle_running(False)
    bool running() const { return running_.load(); }
    void join();

    OverlayState& overlay() { return overlay_; }
    PreviewState& preview() { return preview_; }

    // one loop iteration, exposed for tests; returns false when it did no frame work
    bool tick();

private:
    void run();
    void init_components();
    void cleanup();
    void report_error(const std::exception& e);
    void status_line(bool is_ads);

    core::ConfigManager& cfg_;
    Options opts_;

    std::unique_ptr<capture::Capture> capture_;
    std::unique_ptr<capture::CaptureWorker> capture_worker_;
    std::unique_ptr<inference::Inference> inference_;
    std::unique_ptr<input::InputBackend> input_;
    detect::TargetTracker tracker_;
    clarity::aim::Response aim_;
    clarity::aim::Curve curve_;
    aim::Autofire autofire_;

    OverlayState overlay_;
    PreviewState preview_;

    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_{false};

    // per-run loop state
    std::uint64_t last_seq_ = 0;
    std::uint64_t frames_ = 0;
    double last_preview_ = 0.0;
    double aim_log_ts_ = 0.0;
    double status_ts_ = 0.0;
    double err_log_ts_ = 0.0;
    int err_count_ = 0;
    double center_x_ = 0.0;
    double center_y_ = 0.0;
    double stick_active_x_ = 0.0;
    bool stick_was_active_ = false;
    bool logged_shape_ = false;
    bool timer_period_ = false;
    std::unique_ptr<core::timing::ScopedTimerPeriod> period_;
};

}  // namespace clarity::payload::runtime
