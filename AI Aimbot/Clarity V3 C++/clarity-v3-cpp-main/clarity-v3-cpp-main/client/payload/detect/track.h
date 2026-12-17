#pragma once
// Port of TargetTracker (oracle main.py:1513-1573).
//
// Stickiness rules, all deliberate: prefer the box that still matches the previous target,
// only switch to a better one when it is meaningfully closer (switch_ratio), and hold the
// previous box for `grace_frames` after it disappears before giving up.
//
// Returns an index rather than a copy so the caller keeps one authoritative detection list
// (the oracle relies on list identity for its "is this the same box" checks).

#include "payload/detect/postprocess.h"

#include <cstddef>
#include <optional>
#include <vector>

namespace clarity::payload::detect {

class TargetTracker {
public:
    TargetTracker(double match_iou = 0.30, double switch_ratio = 0.55,
                  int grace_frames = 5);

    // oracle select(); nullopt == python None
    std::optional<std::size_t> select(const std::vector<Detection>& detections, double cx,
                                      double cy);

    void reset();

    // last decision detail, for the status log / tests
    bool switched() const { return switched_; }
    int missed_frames() const { return missed_frames_; }

private:
    bool matches(const Detection& det, const Detection& prev) const;

    double match_iou_;
    double switch_ratio_;
    int grace_frames_;

    std::optional<Detection> prev_;
    int missed_frames_ = 0;
    bool switched_ = false;
};

}  // namespace clarity::payload::detect
