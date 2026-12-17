// Annotation raster + streamproof affinity.
//
// The raster is asserted on a tiny frame where every expected pixel is derivable by hand:
// boxes, lines, circles, the digit font and clipping. Streamproof is checked against a real
// message-only window.

#include "check.h"
#include "core/streamproof.h"
#include "payload/render/annotate.h"

#include <windows.h>

using namespace clarity::payload;

namespace {

capture::Frame make_frame(int width, int height) {
    capture::Frame f;
    f.width = width;
    f.height = height;
    f.stride = width * 4;
    f.bgra.assign(static_cast<std::size_t>(f.stride) * height, 0);
    return f;
}

render::Bgr at(const capture::Frame& f, int x, int y) {
    const std::uint8_t* p =
        f.bgra.data() + static_cast<std::size_t>(y) * f.stride + static_cast<std::size_t>(x) * 4;
    return render::Bgr{p[0], p[1], p[2]};
}

bool painted(const capture::Frame& f, int x, int y) {
    const auto c = at(f, x, y);
    return c.r != 0 || c.g != 0 || c.b != 0;   // the target marker is pure green
}

}  // namespace

int run();

int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    const render::Bgr white{255, 255, 255};

    // --- rect edges only, interior untouched -----------------------------------
    {
        auto f = make_frame(20, 20);
        render::draw_rect(f, 2, 3, 10, 12, white);
        CHECK(painted(f, 2, 3));
        CHECK(painted(f, 10, 12));
        CHECK(painted(f, 6, 3));      // top edge
        CHECK(!painted(f, 6, 7));     // interior
    }

    // --- line is continuous (Bresenham) ---------------------------------------
    {
        auto f = make_frame(20, 20);
        render::draw_line(f, 0, 0, 19, 19, white);
        for (int i = 0; i < 20; ++i) CHECK(painted(f, i, i));
    }

    // --- circle paints the rim, not the middle --------------------------------
    {
        auto f = make_frame(40, 40);
        render::draw_circle(f, 20, 20, 10, white);
        CHECK(painted(f, 20, 10));
        CHECK(painted(f, 20, 30));
        CHECK(!painted(f, 20, 20));
    }

    // --- clipping: drawing outside the frame must not write out of bounds -----
    {
        auto f = make_frame(8, 8);
        render::draw_rect(f, -5, -5, 40, 40, white);
        render::draw_line(f, -3, 20, 20, -3, white);
        render::draw_circle(f, 0, 0, 30, white);
        render::draw_text(f, -4, -4, "0.99", white, 2);
        CHECK_EQ(f.bgra.size(), static_cast<std::size_t>(8 * 4) * 8);
    }

    // --- text advances and only draws glyph pixels ----------------------------
    {
        auto f = make_frame(40, 12);
        render::draw_text(f, 1, 1, "0.5", white);
        int painted_count = 0;
        for (int y = 0; y < 12; ++y) {
            for (int x = 0; x < 40; ++x) {
                if (painted(f, x, y)) ++painted_count;
            }
        }
        CHECK(painted_count > 10);
    }

    // --- annotate: target vs non-target colour, label, marker ------------------
    {
        auto f = make_frame(120, 80);
        std::vector<detect::Detection> dets = {
            {10, 20, 50, 70, 0.87, 0},
            {60, 20, 100, 70, 0.42, 0},
        };
        render::annotate_frame(f, dets, 0, render::Bgr{0, 0, 255}, false, false);

        // target box is red, the other grey (r==0 in both, so compare g/b)
        const auto target_px = at(f, 10, 20);
        const auto other_px = at(f, 60, 20);
        CHECK_EQ(static_cast<int>(target_px.r), 255);
        CHECK_EQ(static_cast<int>(other_px.r), 160);
        CHECK_EQ(static_cast<int>(other_px.g), 160);

        // "0.87" label above the first box, clamped into the frame
        bool label_painted = false;
        for (int x = 0; x < 40; ++x) {
            for (int y = 0; y < 20; ++y) {
                if (painted(f, x, y)) label_painted = true;
            }
        }
        CHECK(label_painted);

        // target marker at the box centre
        CHECK(painted(f, 30, 45));
    }

    // --- empty detections and zero-size frames are safe -----------------------
    {
        auto f = make_frame(10, 10);
        render::annotate_frame(f, {}, static_cast<std::size_t>(-1), white, true, true);
        capture::Frame empty;
        render::annotate_frame(empty, {}, 0, white, false, false);
    }

    // --- streamproof against a real window ------------------------------------
    {
        HWND hwnd = CreateWindowExW(0, L"STATIC", L"sp", 0, 0, 0, 10, 10, nullptr, nullptr,
                                    GetModuleHandleW(nullptr), nullptr);
        CHECK(hwnd != nullptr);
        if (hwnd) {
            CHECK(clarity::core::set_capture_exclusion(hwnd, true));
            CHECK(clarity::core::set_capture_exclusion(hwnd, false));
            DestroyWindow(hwnd);
        }
        CHECK(!clarity::core::set_capture_exclusion(nullptr, true));
    }

    return clarity::check::finish("annotate_streamproof");
}
