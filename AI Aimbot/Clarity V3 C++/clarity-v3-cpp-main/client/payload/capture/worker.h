#pragma once
// Port of CaptureWorker (oracle main.py:1233-1284).
//
// Grabs frames on its own thread so screen capture overlaps inference: the aim loop
// always consumes the newest frame instead of blocking on the next grab. Publishes
// (seq, frame) under a condition variable; the consumer waits for a new seq - no
// polling, and no pacing in the consumer. Capture rate is paced HERE to
// cfg.capture_fps (oracle docstring :1234-1238).
//
// Threading model, matching the oracle: one writer (the worker thread), consumers
// only ever read the published pair under the mutex. The config is read through the
// caller's ConfigManager each iteration (oracle :1253), like the oracle reads the
// live object through its lock.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>

#include "core/config.h"
#include "payload/capture/capture.h"

namespace clarity::payload::capture {

class CaptureWorker {
public:
    // oracle __init__(capture, cfg) (:1240-1247)
    CaptureWorker(Capture& capture, clarity::core::ConfigManager& cfg);
    ~CaptureWorker();  // stop() + join: a dropped worker must not outlive its state

    CaptureWorker(const CaptureWorker&) = delete;
    CaptureWorker& operator=(const CaptureWorker&) = delete;

    void start();   // threading.Thread.start() - the runtime calls it (:2300)

    // oracle stop (:1281-1284): set the stop event and wake all waiters.
    void stop();

    struct Published {
        std::uint64_t seq = 0;
        std::shared_ptr<const Frame> frame;   // null until the first publish
    };

    // oracle wait_frame (:1274-1279): block until a frame newer than last_seq is
    // published (or timeout), then return the CURRENT (seq, frame) - possibly
    // unchanged after a timeout, which the caller detects by comparing seq.
    Published wait_frame(std::uint64_t last_seq, double timeout_s = 0.5);

private:
    void run();       // oracle run (:1249-1272)

    Capture& capture_;
    clarity::core::ConfigManager& cfg_;

    std::mutex cond_mutex_;                // self._cond
    std::condition_variable cond_;
    std::shared_ptr<const Frame> frame_;   // self._frame
    std::uint64_t seq_ = 0;                // self._seq

    std::thread thread_;
    std::atomic<bool> stop_event_{false};  // self._stop_event
};

}  // namespace clarity::payload::capture
