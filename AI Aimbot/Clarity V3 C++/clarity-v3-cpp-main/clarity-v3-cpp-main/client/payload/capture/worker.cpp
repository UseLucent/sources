#include "payload/capture/worker.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace clarity::payload::capture {
namespace {

using Clock = std::chrono::steady_clock;   // stands in for time.perf_counter

double seconds_since(Clock::time_point t0) {
    return std::chrono::duration<double>(Clock::now() - t0).count();
}

// time.sleep() equivalent. The oracle's worker relies on 1 ms sleep granularity
// being active - the runtime loop raises it with timeBeginPeriod(1) for the whole
// process (oracle main.py:2245-2252) and the worker comment says so (:1261). Python
// 3.10 rounds a sleep up to the next whole millisecond; Sleep(ceil) matches.
void py_sleep(double seconds) {
    const double ms = std::ceil(seconds * 1000.0);
    Sleep(static_cast<DWORD>(ms));
}

}  // namespace

// oracle __init__ (:1240-1247)
CaptureWorker::CaptureWorker(Capture& capture, clarity::core::ConfigManager& cfg)
    : capture_(capture), cfg_(cfg) {}

CaptureWorker::~CaptureWorker() {
    stop();                                   // daemon-thread teardown, but safe
    if (thread_.joinable()) thread_.join();
}

void CaptureWorker::start() {
    if (thread_.joinable()) return;           // Thread.start() twice would raise
    stop_event_.store(false);
    thread_ = std::thread([this] { run(); });
}

// oracle run (:1249-1272)
void CaptureWorker::run() {
    while (!stop_event_.load()) {
        const Clock::time_point t0 = Clock::now();          // t0 = perf_counter (:1251)
        const clarity::core::Config* c = nullptr;
        std::optional<Frame> frame;
        try {
            c = &cfg_.get();                                // c = self._cfg.get() (:1253)
            capture_.update_fov(c->fov_size);               // (:1254)
            frame = capture_.capture();                     // (:1255)
        } catch (...) {
            // capture() itself never throws, but the oracle wraps the whole trio
            py_sleep(0.002);                                // (:1256-1258)
            continue;
        }
        if (!frame) {
            // bettercam: no new frame since last grab - retry quickly
            // (1 ms timer granularity is active while the runtime runs)
            py_sleep(0.0005);                               // (:1259-1263)
            continue;
        }
        {
            std::lock_guard<std::mutex> lock(cond_mutex_);
            frame_ = std::make_shared<const Frame>(std::move(*frame));
            ++seq_;
            cond_.notify_all();                             // (:1264-1267)
        }
        // pace to the configured capture rate (:1268-1272)
        const double ft = 1.0 / static_cast<double>(std::max(1, c->capture_fps));
        const double dt = seconds_since(t0);
        if (dt < ft) py_sleep(ft - dt);
    }
}

// oracle wait_frame (:1274-1279)
CaptureWorker::Published CaptureWorker::wait_frame(std::uint64_t last_seq, double timeout_s) {
    std::unique_lock<std::mutex> lock(cond_mutex_);
    if (seq_ == last_seq) {
        // Condition.wait(timeout): wake early on notify, else after the timeout
        (void)cond_.wait_for(lock, std::chrono::duration<double>(timeout_s));
    }
    return Published{seq_, frame_};
}

// oracle stop (:1281-1284)
void CaptureWorker::stop() {
    stop_event_.store(true);                  // self._stop_event.set()
    {
        std::lock_guard<std::mutex> lock(cond_mutex_);
        cond_.notify_all();                   // with self._cond: notify_all()
    }
}

}  // namespace clarity::payload::capture
