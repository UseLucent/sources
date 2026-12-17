#include "payload/detect/postprocess.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace clarity::payload::detect {
namespace {

// stable descending by confidence, so equal scores keep their arrival order like
// std::stable_sort in the OpenCV path
struct Candidate {
    Detection det;
    std::size_t index;
};

}  // namespace

double iou(const Detection& a, const Detection& b) {
    // oracle main.py:1410-1421
    const double ax1 = a.x1, ay1 = a.y1, ax2 = a.x2, ay2 = a.y2;
    const double bx1 = b.x1, by1 = b.y1, bx2 = b.x2, by2 = b.y2;

    const double ix1 = std::max(ax1, bx1);
    const double iy1 = std::max(ay1, by1);
    const double ix2 = std::min(ax2, bx2);
    const double iy2 = std::min(ay2, by2);

    const double iw = std::max(0.0, ix2 - ix1);
    const double ih = std::max(0.0, iy2 - iy1);
    const double inter = iw * ih;

    const double uni = (ax2 - ax1) * (ay2 - ay1) + (bx2 - bx1) * (by2 - by1) - inter;
    return uni > 0.0 ? inter / uni : 0.0;
}

std::vector<std::size_t> nms(const std::vector<Detection>& dets, double iou_threshold,
                             double conf_threshold, std::size_t max_det) {
    // cv2.dnn.NMSBoxes: keep scores strictly above the threshold
    std::vector<Candidate> candidates;
    candidates.reserve(dets.size());
    for (std::size_t i = 0; i < dets.size(); ++i) {
        if (dets[i].conf > conf_threshold) candidates.push_back({dets[i], i});
    }
    if (candidates.empty()) return {};

    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const Candidate& a, const Candidate& b) {
                         return a.det.conf > b.det.conf;
                     });

    std::vector<bool> suppressed(candidates.size(), false);
    std::vector<std::size_t> kept;

    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (suppressed[i]) continue;
        kept.push_back(candidates[i].index);
        if (kept.size() >= max_det) break;      // oracle caps before returning

        for (std::size_t j = i + 1; j < candidates.size(); ++j) {
            if (suppressed[j]) continue;
            // OpenCV suppresses on strictly greater IoU
            if (iou(candidates[i].det, candidates[j].det) > iou_threshold) {
                suppressed[j] = true;
            }
        }
    }
    return kept;
}

std::vector<Detection> postprocess_native(std::vector<Detection> dets, double conf_threshold,
                                          double iou_threshold) {
    // oracle main.py:1449-1457: conf mask first (>= here), then suppression
    std::vector<Detection> masked;
    masked.reserve(dets.size());
    for (const auto& d : dets) {
        if (d.conf >= conf_threshold) masked.push_back(d);
    }
    if (masked.empty()) return {};

    // suppression indexes into `masked`, so map back through it
    const auto kept = nms(masked, iou_threshold, conf_threshold);
    std::vector<Detection> out;
    out.reserve(kept.size());
    for (const auto idx : kept) out.push_back(masked[idx]);
    return out;
}

Layout classify_shape(std::size_t d1, std::size_t d2, bool three_dim) {
    // oracle main.py:1494-1510
    if (three_dim) {
        if (d2 == 6) return Layout::Native;
        if (d1 >= 5) return Layout::RawYolo;
        return Layout::Unknown;
    }
    // 2-D: only the native [N, 6] form is recognised
    if (d2 == 6) return Layout::Native;
    return Layout::Unknown;
}

}  // namespace clarity::payload::detect
