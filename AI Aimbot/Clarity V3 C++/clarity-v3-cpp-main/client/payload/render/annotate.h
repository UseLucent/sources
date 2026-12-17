#pragma once
// Port of annotate_frame (oracle main.py:1628-1669): boxes, confidence labels and a
// target marker drawn into the frame that feeds the live viewer.
//
// No OpenCV, so this is a small raster: clips everything to the frame, blends nothing
// (solid colours like cv2), and uses a built-in 5x7 digit font in place of cv2.putText's
// Hershey face. The FOV circle, crosshair and tracers are the GUI overlay's job, not this.

#include "payload/capture/capture.h"
#include "payload/detect/postprocess.h"

namespace clarity::payload::render {

struct Bgr {
    std::uint8_t b;
    std::uint8_t g;
    std::uint8_t r;
};

// oracle _hex_to_bgr default is (232, 0, 107) in BGR
inline constexpr Bgr kDefaultBgr{232, 0, 107};

// Draws onto `frame` (BGRA). `target` is an index into `detections` or npos.
void annotate_frame(capture::Frame& frame, const std::vector<detect::Detection>& detections,
                    std::size_t target, Bgr colour, bool corner_boxes, bool outlines);

// Primitive layer, exposed for tests.
void draw_rect(capture::Frame& frame, int x1, int y1, int x2, int y2, Bgr colour);
void draw_line(capture::Frame& frame, int x1, int y1, int x2, int y2, Bgr colour);
void draw_circle(capture::Frame& frame, int cx, int cy, int radius, Bgr colour);
void draw_disc(capture::Frame& frame, int cx, int cy, int radius, Bgr colour);
void draw_digit(capture::Frame& frame, int x, int y, char ch, Bgr colour, int scale = 1);
void draw_text(capture::Frame& frame, int x, int y, const char* text, Bgr colour, int scale = 1);

}  // namespace clarity::payload::render
