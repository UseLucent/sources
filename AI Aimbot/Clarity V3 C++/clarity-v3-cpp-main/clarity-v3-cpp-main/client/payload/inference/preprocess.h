#pragma once
// Port of Inference.preprocess (oracle main.py:1370-1397).
//
// Frames arrive BGRA with an explicit stride (see payload/capture/capture.h), so the
// de-alpha happens here by reading channel offsets, exactly like the oracle's
// frame[:, :, 2] / [:, :, 1] / [:, :, 0] slices over a BGRA view.
//
// Fast path (frame already the model size, the normal case because the runtime sizes the
// capture region to the model): three strided passes straight into the CHW float buffer.
// General path: bilinear letterbox to the model size with 114 padding, then the same
// channel extraction.

#include "payload/capture/capture.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace clarity::payload::inference {

inline constexpr std::uint8_t kLetterboxPad = 114;
// cv2.INTER_LINEAR is bilinear; the general path reproduces it
float bilinear_sample(const std::uint8_t* src, int width, int height, int stride, double x,
                      double y);

// Writes model_h * model_w * 3 floats (planar RGB, /255) into `out`, which must be at
// least that large.
void preprocess(const capture::Frame& frame, int model_w, int model_h, float* out);

// Convenience overload sizing the buffer for the caller.
std::vector<float> preprocess(const capture::Frame& frame, int model_w, int model_h);

}  // namespace clarity::payload::inference
