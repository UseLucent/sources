#include "payload/render/annotate.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace clarity::payload::render {
namespace {

inline void put(capture::Frame& frame, int x, int y, Bgr colour) {
    if (x < 0 || y < 0 || x >= frame.width || y >= frame.height) return;
    std::uint8_t* px = frame.bgra.data() + static_cast<std::size_t>(y) * frame.stride +
                       static_cast<std::size_t>(x) * 4;
    px[0] = colour.b;
    px[1] = colour.g;
    px[2] = colour.r;
    px[3] = 0xFF;
}

// 5x7 glyphs, digits + '.' only - enough for a two-decimal confidence
constexpr std::uint8_t kGlyphDigits[10][7] = {
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}, {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E},
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C},
};
constexpr std::uint8_t kGlyphDot[7] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C};

void draw_glyph(capture::Frame& frame, int x, int y, const std::uint8_t* rows, Bgr colour,
                int scale) {
    for (int gy = 0; gy < 7; ++gy) {
        const std::uint8_t bits = rows[gy];
        for (int gx = 0; gx < 5; ++gx) {
            if ((bits & (1 << (4 - gx))) == 0) continue;
            for (int sy = 0; sy < scale; ++sy) {
                for (int sx = 0; sx < scale; ++sx) {
                    put(frame, x + gx * scale + sx, y + gy * scale + sy, colour);
                }
            }
        }
    }
}

}  // namespace

void draw_rect(capture::Frame& frame, int x1, int y1, int x2, int y2, Bgr colour) {
    if (x2 < x1) std::swap(x1, x2);
    if (y2 < y1) std::swap(y1, y2);
    // clamp to the frame first: an unclamped box far outside it would still step every
    // pixel of its extent, all of them discarded by put()
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    if (x2 >= frame.width) x2 = frame.width - 1;
    if (y2 >= frame.height) y2 = frame.height - 1;
    if (x1 > x2 || y1 > y2) return;
    for (int x = x1; x <= x2; ++x) {
        put(frame, x, y1, colour);
        put(frame, x, y2, colour);
    }
    for (int y = y1; y <= y2; ++y) {
        put(frame, x1, y, colour);
        put(frame, x2, y, colour);
    }
}

void draw_line(capture::Frame& frame, int x1, int y1, int x2, int y2, Bgr colour) {
    // reject lines entirely outside the frame; partially-outside ones still walk their full
    // length, which is bounded by the box clamp above in practice
    const int w = frame.width;
    const int h = frame.height;
    if ((x1 < -4096 && x2 < -4096) || (y1 < -4096 && y2 < -4096) ||
        (x1 > w + 4096 && x2 > w + 4096) || (y1 > h + 4096 && y2 > h + 4096)) {
        return;
    }
    int dx = std::abs(x2 - x1);
    int dy = -std::abs(y2 - y1);
    const int sx = x1 < x2 ? 1 : -1;
    const int sy = y1 < y2 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        put(frame, x1, y1, colour);
        if (x1 == x2 && y1 == y2) break;
        const int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x1 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y1 += sy;
        }
    }
}

void draw_circle(capture::Frame& frame, int cx, int cy, int radius, Bgr colour) {
    if (radius <= 0) return;
    // a circle whose bounding box misses the frame draws nothing
    if (cx + radius < 0 || cy + radius < 0 || cx - radius >= frame.width ||
        cy - radius >= frame.height) {
        return;
    }
    int x = radius;
    int y = 0;
    int err = 1 - radius;
    while (x >= y) {
        put(frame, cx + x, cy + y, colour);
        put(frame, cx + y, cy + x, colour);
        put(frame, cx - y, cy + x, colour);
        put(frame, cx - x, cy + y, colour);
        put(frame, cx - x, cy - y, colour);
        put(frame, cx - y, cy - x, colour);
        put(frame, cx + y, cy - x, colour);
        put(frame, cx + x, cy - y, colour);
        ++y;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            --x;
            err += 2 * (y - x) + 1;
        }
    }
}

void draw_disc(capture::Frame& frame, int cx, int cy, int radius, Bgr colour) {
    for (int dy = -radius; dy <= radius; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
            if (dx * dx + dy * dy <= radius * radius) put(frame, cx + dx, cy + dy, colour);
        }
    }
}

void draw_digit(capture::Frame& frame, int x, int y, char ch, Bgr colour, int scale) {
    if (ch >= '0' && ch <= '9') {
        draw_glyph(frame, x, y, kGlyphDigits[ch - '0'], colour, scale);
    } else if (ch == '.') {
        draw_glyph(frame, x, y, kGlyphDot, colour, scale);
    }
}

void draw_text(capture::Frame& frame, int x, int y, const char* text, Bgr colour, int scale) {
    if (text == nullptr) return;
    int cursor = x;
    for (const char* p = text; *p != '\0'; ++p) {
        draw_digit(frame, cursor, y, *p, colour, scale);
        cursor += 6 * scale;
    }
}

// oracle :1628-1669. Corner style, outlines and the target marker all mirror the oracle;
// the confidence label is drawn as text at the box's top-left.
void annotate_frame(capture::Frame& frame, const std::vector<detect::Detection>& detections,
                    std::size_t target, Bgr colour, bool corner_boxes, bool outlines) {
    if (frame.width <= 0 || frame.height <= 0 || frame.bgra.empty()) return;

    const Bgr black{0, 0, 0};
    const Bgr grey{160, 160, 160};

    for (std::size_t i = 0; i < detections.size(); ++i) {
        const auto& d = detections[i];
        const int ix1 = static_cast<int>(d.x1);
        const int iy1 = static_cast<int>(d.y1);
        const int ix2 = static_cast<int>(d.x2);
        const int iy2 = static_cast<int>(d.y2);
        const Bgr box_colour = (i == target) ? colour : grey;

        if (corner_boxes) {
            const int seg = static_cast<int>(0.25 * std::min(ix2 - ix1, iy2 - iy1));
            const int corners[4][4] = {
                {ix1, iy1, ix1 + seg, iy1}, {ix1, iy1, ix1, iy1 + seg},
                {ix2, iy1, ix2 - seg, iy1}, {ix2, iy1, ix2, iy1 + seg},
            };
            const int corners2[4][4] = {
                {ix1, iy2, ix1 + seg, iy2}, {ix1, iy2, ix1, iy2 - seg},
                {ix2, iy2, ix2 - seg, iy2}, {ix2, iy2, ix2, iy2 - seg},
            };
            for (const auto& c : {corners[0], corners[1], corners[2], corners[3]}) {
                if (outlines) draw_line(frame, c[0], c[1], c[2], c[3], black);
            }
            for (const auto& c : {corners2[0], corners2[1], corners2[2], corners2[3]}) {
                if (outlines) draw_line(frame, c[0], c[1], c[2], c[3], black);
            }
            for (const auto& c : {corners[0], corners[1], corners[2], corners[3]}) {
                draw_line(frame, c[0], c[1], c[2], c[3], box_colour);
            }
            for (const auto& c : {corners2[0], corners2[1], corners2[2], corners2[3]}) {
                draw_line(frame, c[0], c[1], c[2], c[3], box_colour);
            }
        } else {
            if (outlines) {
                draw_rect(frame, ix1 - 1, iy1 - 1, ix2 + 1, iy2 + 1, black);
                draw_rect(frame, ix1 + 1, iy1 + 1, ix2 - 1, iy2 - 1, black);
            }
            draw_rect(frame, ix1, iy1, ix2, iy2, box_colour);
        }

        // confidence, two decimals ("%.2f" without the float formatting machinery)
        char label[8];
        const int thousandths = static_cast<int>(std::lround(d.conf * 100.0));
        label[0] = static_cast<char>('0' + (thousandths / 100) % 10);
        label[1] = '.';
        label[2] = static_cast<char>('0' + (thousandths / 10) % 10);
        label[3] = static_cast<char>('0' + thousandths % 10);
        label[4] = '\0';
        draw_text(frame, ix1, std::max(iy1 - 9, 0), label, box_colour);
    }

    if (target < detections.size()) {
        const auto& d = detections[target];
        const int tx = static_cast<int>((d.x1 + d.x2) / 2.0);
        const int ty = static_cast<int>((d.y1 + d.y2) / 2.0);
        draw_disc(frame, tx, ty, 2, Bgr{0, 255, 0});
    }
}

}  // namespace clarity::payload::render
