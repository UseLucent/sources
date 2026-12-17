#pragma once
// Thread-safe last-value handoff from the runtime loop to whatever draws.
//
// Both channels are single-writer (the loop) / many-reader, and readers only ever need the
// newest value, so a mutex plus a swap is enough and nothing allocates per frame on the
// reader side. Ports the oracle's OverlayState / PreviewState (main.py:1666-1679,
// 1816-1833).

#include "payload/capture/capture.h"
#include "payload/detect/postprocess.h"

#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace clarity::payload::runtime {

struct OverlayFrame {
    std::vector<detect::Detection> detections;
    // index into `detections`, or npos
    std::size_t target = static_cast<std::size_t>(-1);
    double fov = 0.0;
    capture::Region region{};
    double model_width = 0.0;
};

class OverlayState {
public:
    void publish(std::vector<detect::Detection> detections, std::size_t target, double fov,
                 const capture::Region& region, double model_width) {
        std::lock_guard<std::mutex> lock(lock_);
        frame_.detections = std::move(detections);
        frame_.target = target;
        frame_.fov = fov;
        frame_.region = region;
        frame_.model_width = model_width;
        ++seq_;
    }

    // returns false until the first publish
    bool snapshot(OverlayFrame& out, std::uint64_t& seq) const {
        std::lock_guard<std::mutex> lock(lock_);
        if (seq_ == 0) return false;
        out = frame_;
        seq = seq_;
        return true;
    }

    std::uint64_t seq() const {
        std::lock_guard<std::mutex> lock(lock_);
        return seq_;
    }

private:
    mutable std::mutex lock_;
    OverlayFrame frame_{};
    std::uint64_t seq_ = 0;
};

class PreviewState {
public:
    void publish(std::shared_ptr<const capture::Frame> frame) {
        std::lock_guard<std::mutex> lock(lock_);
        frame_ = std::move(frame);
        ++seq_;
    }

    bool snapshot(std::shared_ptr<const capture::Frame>& out, std::uint64_t& seq) const {
        std::lock_guard<std::mutex> lock(lock_);
        if (seq_ == 0 || !frame_) return false;
        out = frame_;
        seq = seq_;
        return true;
    }

private:
    mutable std::mutex lock_;
    std::shared_ptr<const capture::Frame> frame_;
    std::uint64_t seq_ = 0;
};

}  // namespace clarity::payload::runtime
