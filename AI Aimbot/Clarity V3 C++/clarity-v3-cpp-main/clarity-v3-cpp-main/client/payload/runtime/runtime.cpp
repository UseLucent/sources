#include "payload/runtime/runtime.h"

#include "core/timing.h"
#include "payload/capture/capture.h"
#include "payload/detect/postprocess.h"
#include "core/colour.h"
#include "payload/input/sendinput.h"
#include "payload/render/annotate.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <exception>
#include <utility>

namespace clarity::payload::runtime {
namespace {

void default_log(const std::string& line) { std::printf("%s\n", line.c_str()); }

std::size_t index_of(const std::optional<std::size_t>& target) {
    return target ? *target : static_cast<std::size_t>(-1);
}

}  // namespace

Runtime::Runtime(core::ConfigManager& cfg, Options options)
    : cfg_(cfg), opts_(std::move(options)) {
    if (!opts_.log) opts_.log = &default_log;
    if (!opts_.hotkey_held) {
        opts_.hotkey_held = [](std::string_view key) { return core::hotkey_held(key); };
    }
    if (!opts_.ads_held) opts_.ads_held = [] { return core::mouse_held("right"); };
    curve_.seed(0xC1A17u);
}

Runtime::~Runtime() {
    stop();
    join();
}

void Runtime::prepare() {
    if (capture_) return;
    init_components();
}

void Runtime::start() {
    if (running_.exchange(true)) return;
    // assigning to a joinable std::thread terminates, so reap a previous run first
    if (thread_.joinable()) thread_.join();
    stop_.store(false);
    thread_ = std::thread([this] { run(); });
}

void Runtime::stop() {
    stop_.store(true);
    if (capture_worker_) capture_worker_->stop();
}

void Runtime::join() {
    if (thread_.joinable()) thread_.join();
    running_.store(false);
}

void Runtime::run() {
    try {
        if (!capture_) init_components();   // prepare() may already have done this
        while (!stop_.load()) {
            (void)tick();
        }
    } catch (const std::exception& e) {
        opts_.log(std::string("[Runtime] FATAL - loop crashed: ") + e.what());
    } catch (...) {
        opts_.log("[Runtime] FATAL - loop crashed: unknown exception");
    }
    try {
        cleanup();
    } catch (...) {
    }
    running_.store(false);
}

void Runtime::init_components() {
    // 1 ms sleep granularity for the whole loop (oracle :2245-2252)
    period_ = std::make_unique<core::timing::ScopedTimerPeriod>();
    timer_period_ = period_->raised();
    opts_.log("[Runtime] Initializing...");

    const core::Config c = cfg_.snapshot();

    capture_ = opts_.make_capture ? opts_.make_capture()
                                  : std::make_unique<capture::Capture>(c.fov_size,
                                                                       c.capture_backend);

    if (!opts_.make_inference) {
        inference::Options iopts;
        iopts.preferred_device = c.inference_device;
        iopts.log = opts_.log;
        opts_.log("[Runtime] Loading model: " + std::filesystem::path(c.model_path).filename().string());
        inference_ = std::make_unique<inference::Inference>(c.model_path, c.fov_size,
                                                            std::move(iopts));
        try {
            opts_.log("[Runtime] Model loaded: " +
                      std::filesystem::path(c.model_path).filename().string() + " (input " +
                      std::to_string(inference_->model_w()) + "x" +
                      std::to_string(inference_->model_h()) + ", " +
                      inference_->active_provider() + ")");
        } catch (...) {
        }
    } else {
        inference_ = opts_.make_inference();
    }

    // capture region auto-matches the model's native input size (oracle :2280-2285)
    if (inference_ && inference_->model_w() > 0 &&
        c.fov_size != inference_->model_w()) {
        cfg_.apply(nlohmann::json{{"fov_size", inference_->model_w()}});
        opts_.log("[Runtime] Capture size auto-set to model input (" +
                  std::to_string(inference_->model_w()) + "px)");
    }

    const core::Config c2 = cfg_.snapshot();
    input_ = opts_.make_input ? opts_.make_input(c2) : std::make_unique<input::SendInputBackend>();
    if (!input_->is_available()) {
        opts_.log("[Runtime] Input backend '" + c2.input_backend +
                  "' not available, falling back to SendInput");
        input_ = std::make_unique<input::SendInputBackend>();
    }

    center_x_ = c2.fov_size / 2.0;
    center_y_ = c2.fov_size / 2.0;

    if (!opts_.inline_capture) {
        capture_worker_ = std::make_unique<capture::CaptureWorker>(*capture_, cfg_);
        capture_worker_->start();
    }
    opts_.log("[Runtime] Loop started");

    const bool passthrough = c2.input_backend == "clarityaim" ||
                             (c2.input_backend == "ds4_rewasd" && c2.ds4_passthrough);
    opts_.log("[Runtime] backend=" + c2.input_backend + " passthrough=" +
              (passthrough ? "on" : "off"));

    status_ts_ = core::timing::now_s();
    err_log_ts_ = 0.0;
    aim_log_ts_ = 0.0;
    logged_shape_ = false;
}

bool Runtime::tick() {
    if (!capture_ || !inference_ || !input_) return false;

    try {
        // read a fresh config snapshot each frame, as the oracle does (:2334)
        const core::Config c = cfg_.snapshot();   // torn-read free, unlike get()
        center_x_ = c.fov_size / 2.0;
        center_y_ = c.fov_size / 2.0;
        const bool is_ads = opts_.ads_held();   // one check per frame, reused (:2337-2338)

        std::shared_ptr<const capture::Frame> frame;
        if (opts_.inline_capture) {
            auto grabbed = capture_->capture();
            if (!grabbed) return false;
            frame = std::make_shared<const capture::Frame>(std::move(*grabbed));
            ++last_seq_;
        } else {
            const auto published = capture_worker_->wait_frame(last_seq_, 0.5);
            if (published.seq == last_seq_ || !published.frame) return false;
            last_seq_ = published.seq;
            frame = published.frame;
        }

        const auto output = inference_->run(*frame);
        if (!output) return false;

        std::vector<detect::Detection> detections;
        if (!output->shape.empty()) {
            const std::size_t channels = output->rows();
            const std::size_t anchors = output->cols();
            if (output->three_dim()) {
                if (output->shape[2] == 6) {
                    // native layout: [1, N, 6], so N is the row count here
                    const std::size_t count = output->rows();
                    const float* p = output->data.data();
                    // a malformed shape must not read past the buffer
                    const std::size_t fitting = output->data.size() / 6;
                    detections.reserve(std::min(count, fitting));
                    for (std::size_t i = 0; i < count && i < fitting; ++i, p += 6) {
                        detections.push_back(detect::Detection{p[0], p[1], p[2], p[3], p[4],
                                                               static_cast<int>(p[5])});
                    }
                    detections = detect::postprocess_native(std::move(detections),
                                                            c.confidence_threshold,
                                                            c.nms_threshold);
                } else if (channels >= 5) {
                    detections = detect::postprocess_raw_yolo(
                        std::span<const float>(output->data), channels, anchors,
                        c.confidence_threshold, c.nms_threshold);
                }
            }
        }

        if (!logged_shape_) {
            logged_shape_ = true;
            std::string shape;
            for (auto d : output->shape) shape += std::to_string(d) + " ";
            opts_.log("[Model] output shape=[" + shape + "] detections@first-frame=" +
                      std::to_string(detections.size()));
        }

        // model space -> capture space (oracle :2360-2367)
        const double space_w = static_cast<double>(c.fov_size);
        const double scale = inference_->model_w() > 0
                                 ? space_w / static_cast<double>(inference_->model_w())
                                 : 1.0;
        if (scale != 1.0) {
            for (auto& d : detections) {
                d.x1 *= scale;
                d.y1 *= scale;
                d.x2 *= scale;
                d.y2 *= scale;
            }
        }

        // ignore own player (Fortnite hip-fire): drop left-of-frame (:2369-2372)
        if (c.ignore_own_player && !is_ads) {
            detections.erase(std::remove_if(detections.begin(), detections.end(),
                                            [&](const detect::Detection& d) {
                                                return (d.x1 + d.x2) * 0.5 < 0.35 * space_w;
                                            }),
                             detections.end());
        }

        const auto target = tracker_.select(detections, center_x_, center_y_);

        // ds4 passthrough gates assist on the physical trigger instead of the hotkey
        const bool ds4_pass = c.input_backend == "ds4_rewasd" && c.ds4_passthrough;
        const bool assist_on =
            target.has_value() && c.aim_enabled && (ds4_pass || opts_.hotkey_held(c.aim_hotkey));

        bool driving = false;
        if (assist_on) {
            const auto& t = detections[*target];
            const double bbox_h = t.y2 - t.y1;

            double aim_frac = c.custom_offset;
            if (c.aim_bone == "head") {
                aim_frac = 0.10;
            } else if (c.aim_bone == "neck") {
                aim_frac = 0.20;
            } else if (c.aim_bone == "torso") {
                aim_frac = 0.35;
            }

            const double target_x = (t.x1 + t.x2) / 2.0;
            const double target_y = t.y1 + aim_frac * bbox_h;

            const double fov = is_ads ? c.ads_fov : c.regular_fov;
            const double dist = std::hypot(target_x - center_x_, target_y - center_y_);

            if (dist <= fov / 2.0) {
                const double strength = is_ads ? c.ads_strength : c.regular_strength;
                clarity::aim::Params params{
                    .strength = strength,
                    .smoothing = c.smoothing / 100.0,
                    .deadzone_x = c.deadzone_x,
                    .deadzone_y = c.deadzone_y,
                    .micro_zone = c.micro_zone,
                    .micro_gain = c.micro_gain,
                    .response_curve = c.response_curve,
                };
                auto delta = aim_.compute(target_x, target_y, center_x_, center_y_, params);
                if (c.aim_path == "curve") {
                    delta = curve_.step(delta.dx, delta.dy, dist);
                }

                // always send, even (0,0): that stops a virtual stick coasting
                input_->move(static_cast<int>(std::lround(delta.dx)),
                             static_cast<int>(std::lround(delta.dy)));
                driving = true;

                const double now = core::timing::now_s();
                if (now - aim_log_ts_ >= 0.4) {
                    aim_log_ts_ = now;
                    opts_.log("[Aim:assist] tgt=(" + std::to_string(static_cast<int>(target_x)) +
                              "," + std::to_string(static_cast<int>(target_y)) + ") d=" +
                              std::to_string(static_cast<int>(dist)) + "px conf=" +
                              std::to_string(t.conf));
                }
            }
        }

        if (!driving) {
            aim_.reset();
            if (stick_was_active_) input_->move(0, 0);   // centre the stick on release
        }
        stick_was_active_ = driving;

        // click when the crosshair is inside the box
        if (target) {
            const auto& t = detections[*target];
            const bool on_target = t.x1 <= center_x_ && center_x_ <= t.x2 && t.y1 <= center_y_ &&
                                   center_y_ <= t.y2;
            if (autofire_.update(on_target, c.trigger_enabled, opts_.hotkey_held(c.trigger_hotkey),
                                 /* auto_mode */ false, c.trigger_settle_ms / 1000.0,
                                 c.trigger_pump_ms / 1000.0, core::timing::now_s())) {
                input_->click("left");
            }
        } else {
            autofire_.reset();
        }

        // overlay handoff
        const auto target_index = index_of(target);
        overlay_.publish(detections, target_index,
                         is_ads ? c.ads_fov : c.regular_fov, capture_->get_region(), space_w);

        // preview, throttled to overlay_fps
        if (c.overlay_enabled) {
            const double now = core::timing::now_s();
            const double interval = 1.0 / std::max(1, c.overlay_fps);
            if (now - last_preview_ >= interval) {
                last_preview_ = now;
                // the viewer gets the annotated feed, as the oracle publishes one (E19)
                auto annotated = std::make_shared<capture::Frame>(*frame);
                const auto bgr = core::hex_to_bgr(c.boxes_color);
                render::annotate_frame(*annotated, detections, target_index,
                                       render::Bgr{bgr[0], bgr[1], bgr[2]},
                                       c.boxes_corner, c.boxes_outlines);
                preview_.publish(std::move(annotated));
            }
        }

        ++frames_;
        status_line(is_ads);
        return true;
    } catch (const std::exception& e) {
        report_error(e);
        return false;
    }
}

void Runtime::report_error(const std::exception& e) {
    ++err_count_;
    const double now = core::timing::now_s();
    if (err_count_ <= 3 || now - err_log_ts_ >= 3.0) {
        err_log_ts_ = now;
        opts_.log("[Runtime] Error (#" + std::to_string(err_count_) + "): " + e.what());
    }
}

void Runtime::status_line(bool is_ads) {
    const double now = core::timing::now_s();
    const double dt = now - status_ts_;
    if (dt < 3.0) return;
    const double rate = static_cast<double>(frames_) / dt;
    frames_ = 0;
    status_ts_ = now;
    const core::Config& c = cfg_.get();
    opts_.log("[Status] " + std::to_string(static_cast<int>(rate)) + "fps in=" +
              c.input_backend + " aim=" + (c.aim_enabled ? "ON" : "off") + " ads=" +
              (is_ads ? "Y" : "n") + " fov=" +
              std::to_string(static_cast<int>(is_ads ? c.ads_fov : c.regular_fov)));
}

void Runtime::cleanup() {
    if (capture_worker_) {
        capture_worker_->stop();
        capture_worker_.reset();
    }
    if (capture_) capture_->close();
    inference_.reset();
    if (input_) input_->reset();
    tracker_.reset();
    aim_.reset();
    autofire_.reset();
    curve_.reset();
    if (period_) period_.reset();
    timer_period_ = false;
    opts_.log("[Runtime] Loop stopped");
}

}  // namespace clarity::payload::runtime
