#pragma once
// Port of the box-suppression maths (oracle main.py:1410-1510).
//
// Two output layouts arrive from the two model families:
//   native  [1, N, 6]           x1,y1,x2,y2,conf,cls   (already decoded)
//   raw     [1, 4+nc, anchors]  cx,cy,w,h + class scores (needs decoding + argmax)
//
// The oracle delegates suppression to cv2.dnn.NMSBoxes. The C++ reimplements it with the
// same policy: filter on `score > conf` (strict), stable sort by score descending, greedy
// keep-then-suppress on `iou > threshold`, cap at maxdet. Fixtures pin the tie behaviour.

#include <algorithm>
#include <cstddef>
#include <span>
#include <cstdint>
#include <optional>
#include <vector>

namespace clarity::payload::detect {

struct Detection {
    double x1 = 0;
    double y1 = 0;
    double x2 = 0;
    double y2 = 0;
    double conf = 0;
    int cls = 0;

    // oracle indexes det[0..5]; keep that shape so ports stay literal
    double operator[](std::size_t i) const {
        switch (i) {
            case 0: return x1;
            case 1: return y1;
            case 2: return x2;
            case 3: return y2;
            case 4: return conf;
            default: return cls;
        }
    }
};

// oracle _iou: intersection over union of two xyxy boxes
double iou(const Detection& a, const Detection& b);

// oracle _nms_cv2: cv2.dnn.NMSBoxes equivalent. `max_det` is the oracle's cap.
std::vector<std::size_t> nms(const std::vector<Detection>& dets, double iou_threshold,
                             double conf_threshold, std::size_t max_det = 100);

// oracle _postprocess_native / _postprocess_raw_yolo
std::vector<Detection> postprocess_native(std::vector<Detection> dets, double conf_threshold,
                                          double iou_threshold);
// `data` is CHANNEL-major ([4+classes][anchors], the layout the network emits):
// element(anchor a, channel c) is data[c * anchors + a]. The oracle transposes first.
// Templated on the element type so an onnxruntime float buffer needs no widening pass.
template <typename T>
std::vector<Detection> postprocess_raw_yolo(std::span<const T> data, std::size_t channels,
                                            std::size_t anchors, double conf_threshold,
                                            double iou_threshold, std::size_t max_det = 100) {
    // oracle main.py:1460-1491: squeeze + .T to [anchors, 4+nc], then per-anchor argmax
    if (channels < 5 || anchors == 0) return {};
    if (data.size() < anchors * channels) return {};

    const std::size_t classes = channels - 4;

    std::vector<Detection> decoded;
    // most frames hold far fewer than one-per-anchor candidates; reserving `anchors` costs
    // a ~100 KB allocation every call for no benefit
    decoded.reserve(std::min<std::size_t>(anchors, 256));

    for (std::size_t a = 0; a < anchors; ++a) {
        // channel-major: element(anchor, channel) = data[channel * anchors + anchor]
        auto at = [&](std::size_t channel) {
            return static_cast<double>(data[channel * anchors + a]);
        };

        double confidence = 0.0;
        int class_id = 0;
        if (classes == 1) {
            confidence = at(4);
            class_id = 0;
        } else {
            // argmax over class scores; python np.argmax keeps the FIRST maximum
            double best = at(4);
            for (std::size_t c = 1; c < classes; ++c) {
                if (at(4 + c) > best) {
                    best = at(4 + c);
                    class_id = static_cast<int>(c);
                }
            }
            confidence = best;
        }

        if (confidence < conf_threshold) continue;

        // cx, cy, w, h -> xyxy (oracle lines 1485-1488)
        const double cx = at(0), cy = at(1), w = at(2), h = at(3);
        Detection d;
        d.x1 = cx - w / 2.0;
        d.y1 = cy - h / 2.0;
        d.x2 = cx + w / 2.0;
        d.y2 = cy + h / 2.0;
        d.conf = confidence;
        d.cls = class_id;
        decoded.push_back(d);
    }
    if (decoded.empty()) return {};

    // oracle caps to the top 300 by confidence *before* suppression
    constexpr std::size_t kPreCap = 300;
    if (decoded.size() > kPreCap) {
        std::partial_sort(decoded.begin(),
                          decoded.begin() + static_cast<std::ptrdiff_t>(kPreCap), decoded.end(),
                          [](const Detection& a, const Detection& b) { return a.conf > b.conf; });
        decoded.resize(kPreCap);
    }

    const auto kept = nms(decoded, iou_threshold, conf_threshold, max_det);
    std::vector<Detection> out;
    out.reserve(kept.size());
    for (const auto idx : kept) out.push_back(decoded[idx]);
    return out;
}

inline std::vector<Detection> postprocess_raw_yolo(const std::vector<float>& data,
                                                    std::size_t channels, std::size_t anchors,
                                                    double conf_threshold, double iou_threshold,
                                                    std::size_t max_det = 100) {
    return postprocess_raw_yolo<float>(data, channels, anchors, conf_threshold, iou_threshold,
                                       max_det);
}

// convenience overload: vector callers (fixtures) do not deduce through the span conversion
inline std::vector<Detection> postprocess_raw_yolo(const std::vector<double>& data,
                                                   std::size_t channels, std::size_t anchors,
                                                   double conf_threshold, double iou_threshold,
                                                   std::size_t max_det = 100) {
    return postprocess_raw_yolo<double>(data, channels, anchors, conf_threshold, iou_threshold,
                                        max_det);
}

// oracle postprocess() dispatch. `d1`/`d2` are the two dims after the batch axis.
enum class Layout { Native, RawYolo, Unknown };

Layout classify_shape(std::size_t d1, std::size_t d2, bool three_dim);

}  // namespace clarity::payload::detect
