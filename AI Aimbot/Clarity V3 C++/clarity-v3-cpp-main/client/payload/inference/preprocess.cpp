#include "payload/inference/preprocess.h"

#include <algorithm>
#include <cmath>

namespace clarity::payload::inference {
namespace {

// BGRA channel offsets: planar order is R, G, B -> +2, +1, +0
constexpr std::size_t kChannelOffset[3] = {2, 1, 0};
constexpr float kScale = 1.0f / 255.0f;

inline double clampd(double v, double lo, double hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

// cv2.INTER_LINEAR equivalent for one channel, with edge clamping
float sample_channel(const capture::Frame& frame, double x, double y, std::size_t channel) {
    const double fx = std::floor(x);
    const double fy = std::floor(y);
    const int x0 = static_cast<int>(fx);
    const int y0 = static_cast<int>(fy);
    const double wx = x - fx;
    const double wy = y - fy;

    const int x1 = std::clamp(x0 + 1, 0, frame.width - 1);
    const int y1 = std::clamp(y0 + 1, 0, frame.height - 1);
    const int cx0 = std::clamp(x0, 0, frame.width - 1);
    const int cy0 = std::clamp(y0, 0, frame.height - 1);

    auto at = [&](int px, int py) {
        return static_cast<double>(frame.row(py)[static_cast<std::size_t>(px) * 4 + channel]);
    };

    const double top = at(cx0, cy0) * (1.0 - wx) + at(x1, cy0) * wx;
    const double bottom = at(cx0, y1) * (1.0 - wx) + at(x1, y1) * wx;
    return static_cast<float>(top * (1.0 - wy) + bottom * wy);
}

}  // namespace

float bilinear_sample(const std::uint8_t* src, int width, int height, int stride, double x,
                      double y) {
    const double fx = std::floor(x);
    const double fy = std::floor(y);
    const int x0 = static_cast<int>(fx);
    const int y0 = static_cast<int>(fy);
    const double wx = x - fx;
    const double wy = y - fy;

    const int x1 = std::clamp(x0 + 1, 0, width - 1);
    const int y1 = std::clamp(y0 + 1, 0, height - 1);
    const int cx0 = std::clamp(x0, 0, width - 1);
    const int cy0 = std::clamp(y0, 0, height - 1);

    auto at = [&](int px, int py) {
        return static_cast<double>(
            src[static_cast<std::size_t>(py) * stride + static_cast<std::size_t>(px) * 4]);
    };
    const double top = at(cx0, cy0) * (1.0 - wx) + at(x1, cy0) * wx;
    const double bottom = at(cx0, y1) * (1.0 - wx) + at(x1, y1) * wx;
    return static_cast<float>(top * (1.0 - wy) + bottom * wy);
}

void preprocess(const capture::Frame& frame, int model_w, int model_h, float* out) {
    if (out == nullptr || model_w <= 0 || model_h <= 0) return;
    if (frame.width <= 0 || frame.height <= 0 || frame.bgra.empty()) return;

    const std::size_t plane = static_cast<std::size_t>(model_w) * model_h;

    // --- fast path: capture already matches the model input -------------------
    // One pass over the pixels writing all three planes: the row stays hot in cache
    // instead of being re-read once per channel.
    if (frame.width == model_w && frame.height == model_h) {
        for (int y = 0; y < model_h; ++y) {
            const std::uint8_t* row = frame.row(y);
            const std::size_t offset = static_cast<std::size_t>(y) * model_w;
            float* r = out + offset;
            float* g = out + plane + offset;
            float* b = out + plane * 2 + offset;
            for (int x = 0; x < model_w; ++x) {
                const std::uint8_t* px = row + static_cast<std::size_t>(x) * 4;
                r[x] = static_cast<float>(px[2]) * kScale;
                g[x] = static_cast<float>(px[1]) * kScale;
                b[x] = static_cast<float>(px[0]) * kScale;
            }
        }
        return;
    }

    // --- general path: letterbox (right/bottom pad), then extract --------------
    // The oracle resizes to an integer box (cv2.resize) and pads that, so the effective
    // x and y ratios differ once either side is rounded. Sampling has to use those two
    // ratios, not the single letterbox scale, or the image lands in the wrong place.
    const double scale =
        std::min(static_cast<double>(model_h) / frame.height,
                 static_cast<double>(model_w) / frame.width);
    const int new_w = static_cast<int>(frame.width * scale);
    const int new_h = static_cast<int>(frame.height * scale);
    const double ratio_x = static_cast<double>(new_w) / frame.width;
    const double ratio_y = static_cast<double>(new_h) / frame.height;

    for (std::size_t c = 0; c < 3; ++c) {
        const std::size_t offset = kChannelOffset[c];
        float* dst = out + c * plane;

        for (int y = 0; y < model_h; ++y) {
            float* dst_row = dst + static_cast<std::size_t>(y) * model_w;
            for (int x = 0; x < model_w; ++x) {
                if (x >= new_w || y >= new_h) {
                    dst_row[x] = static_cast<float>(kLetterboxPad) * kScale;
                } else {
                    const double sx =
                        clampd((x + 0.5) / ratio_x - 0.5, 0.0, frame.width - 1.0);
                    const double sy =
                        clampd((y + 0.5) / ratio_y - 0.5, 0.0, frame.height - 1.0);
                    dst_row[x] = sample_channel(frame, sx, sy, offset) * kScale;
                }
            }
        }
    }
}

std::vector<float> preprocess(const capture::Frame& frame, int model_w, int model_h) {
    std::vector<float> out(static_cast<std::size_t>(model_w) * model_h * 3, 0.0f);
    preprocess(frame, model_w, model_h, out.data());
    return out;
}

}  // namespace clarity::payload::inference
