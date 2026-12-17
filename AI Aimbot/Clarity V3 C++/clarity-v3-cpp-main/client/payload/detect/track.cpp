#include "payload/detect/track.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace clarity::payload::detect {
namespace {

// oracle main.py:1522-1527
double center_dist2(const Detection& a, const Detection& b) {
    const double acx = (a.x1 + a.x2) * 0.5;
    const double acy = (a.y1 + a.y2) * 0.5;
    const double bcx = (b.x1 + b.x2) * 0.5;
    const double bcy = (b.y1 + b.y2) * 0.5;
    const double dx = acx - bcx;
    const double dy = acy - bcy;
    return dx * dx + dy * dy;
}

double dist2_to(const Detection& det, double cx, double cy) {
    const double dx = (det.x1 + det.x2) * 0.5 - cx;
    const double dy = (det.y1 + det.y2) * 0.5 - cy;
    return dx * dx + dy * dy;
}

}  // namespace

TargetTracker::TargetTracker(double match_iou, double switch_ratio, int grace_frames)
    : match_iou_(match_iou), switch_ratio_(switch_ratio), grace_frames_(grace_frames) {}

bool TargetTracker::matches(const Detection& det, const Detection& prev) const {
    // oracle main.py:1529-1533
    if (iou(det, prev) >= match_iou_) return true;
    const double gate = 0.6 * std::max(prev.x2 - prev.x1, prev.y2 - prev.y1);
    return center_dist2(det, prev) <= gate * gate;
}

std::optional<std::size_t> TargetTracker::select(const std::vector<Detection>& detections,
                                                 double cx, double cy) {
    // oracle main.py:1535-1568
    std::optional<std::size_t> best;
    double best_d = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < detections.size(); ++i) {
        const double d2 = dist2_to(detections[i], cx, cy);
        if (d2 < best_d) {
            best_d = d2;
            best = i;
        }
    }

    std::optional<std::size_t> cont;
    double cont_d = std::numeric_limits<double>::infinity();
    if (prev_) {
        for (std::size_t i = 0; i < detections.size(); ++i) {
            const double d2 = dist2_to(detections[i], cx, cy);
            if (matches(detections[i], *prev_) && d2 < cont_d) {
                cont_d = d2;
                cont = i;
            }
        }
    }

    std::optional<std::size_t> target;
    const bool best_is_cont = (best && cont && *best == *cont);

    if (cont && best && !best_is_cont && best_d < cont_d * switch_ratio_) {
        target = best;
        switched_ = true;
    } else if (cont) {
        target = cont;
        switched_ = false;
    } else if (best) {
        target = best;
        switched_ = prev_.has_value();
    } else {
        ++missed_frames_;
    }

    if (target) {
        prev_ = detections[*target];
        missed_frames_ = 0;
    } else if (missed_frames_ >= grace_frames_) {
        prev_.reset();
        switched_ = false;
    }

    return target;
}

void TargetTracker::reset() {
    prev_.reset();
    missed_frames_ = 0;
    switched_ = false;
}

}  // namespace clarity::payload::detect
