#include "payload/capture/capture.h"

#include "core/dxgi.h"
#include "payload/capture/dxgi.h"
#include "payload/capture/gdi.h"

#include <windows.h>

#include <cstdio>
#include <exception>
#include <utility>

namespace clarity::payload::capture {
namespace {

void default_log(const std::string& line) {
    std::printf("%s\n", line.c_str());
}

}  // namespace

// oracle __init__ (:1149-1156): fields, then _init(), then _update_region().
Capture::Capture(int fov_size, std::string backend, Options options)
    : fov_size_(fov_size), backend_(std::move(backend)), opts_(std::move(options)) {
    if (!opts_.bettercam) {
        opts_.bettercam = [] { return std::unique_ptr<FrameSource>(new DxsiSource()); };
    }
    if (!opts_.mss) {
        opts_.mss = [] { return std::unique_ptr<FrameSource>(new GdiSource()); };
    }
    if (!opts_.alert) {
        opts_.alert = [](const std::string& title, const std::vector<std::string>& lines) {
            core::console_alert(title, lines);
        };
    }
    if (!opts_.log) opts_.log = default_log;
    init();              // :1155
    update_region();     // :1156
}

Capture::~Capture() {
    close();
}

// oracle _init (:1158-1179)
void Capture::init() {
    if (backend_ == "mss") {
        source_ = opts_.mss();                        // mss.mss() :1159-1161
    } else if (backend_ == "bettercam") {
        try {
            // bettercam.create(output_idx=0, output_color="BGR") :1163-1165
            source_ = opts_.bettercam();
        } catch (const std::exception& e) {
            opts_.log("[Capture] bettercam failed: " + std::string(e.what()) +
                      ", falling back to mss");       // :1167
            opts_.alert("CLARITY - SLOW CAPTURE FALLBACK (mss)", {  // :1168-1176
                "bettercam (DXGI) capture failed and the loop fell back to mss.",
                "mss is 3-5x SLOWER - expect a big detection-FPS drop.",
                "",
                "Error: " + std::string(e.what()),
                "",
                "Fix: update GPU drivers / run the game in borderless windowed,",
                "then restart Clarity.",
            });
            backend_ = "mss";                         // :1178
            source_ = opts_.mss();                    // :1179
        }
    }
    // any other backend string: the oracle leaves _cap None and capture() falls
    // through to `return None` (:1195-1213) - reproduced by source_ == nullptr.
}

// oracle _update_region (:1181-1188)
void Capture::update_region() {
    if (!screen_cached_) {
        // GetSystemMetrics once, not per frame (:1153, :1183-1184)
        if (opts_.screen_size) {
            const auto [w, h] = opts_.screen_size();
            screen_w_ = w;
            screen_h_ = h;
        } else {
            screen_w_ = GetSystemMetrics(SM_CXSCREEN);
            screen_h_ = GetSystemMetrics(SM_CYSCREEN);
        }
        screen_cached_ = true;
    }
    const int cx = screen_w_ / 2;      // python // on positive ints: same as C++ /
    const int cy = screen_h_ / 2;
    const int half = fov_size_ / 2;    // odd fov_size rounds the SIDE down here
    region_ = Region{cx - half, cy - half, cx + half, cy + half};
}

// oracle capture (:1193-1213)
std::optional<Frame> Capture::capture() {
    try {
        if (!source_) {
            return std::nullopt;       // backend neither mss nor bettercam :1213
        }
        return source_->grab(region_);  // both backends: nullopt on no new frame
    } catch (const std::exception& e) {
        opts_.log("[Capture] Error: " + std::string(e.what()));   // :1211
        return std::nullopt;
    } catch (...) {
        opts_.log("[Capture] Error: unknown exception");
        return std::nullopt;
    }
}

// oracle update_fov (:1215-1219)
void Capture::update_fov(int size) {
    if (size != fov_size_) {           // compare-and-skip: no per-frame churn
        fov_size_ = size;
        update_region();
    }
}

// oracle close (:1221-1230)
void Capture::close() {
    if (source_) {
        try {
            source_->release();        // bettercam .release() / mss .close()
        } catch (...) {                // :1228-1229 - swallowed
        }
        source_ = nullptr;             // :1230
    }
}

}  // namespace clarity::payload::capture
