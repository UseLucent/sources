#pragma once
// Port of Capture (oracle main.py:1148-1230).
//
// Parity points, all deliberate:
//   * the region is a centred square of side fov_size on the primary display; an odd
//     fov_size yields a (fov-1)-wide frame because the oracle stores left/right as
//     cx +/- fov//2 (:1185-1188) - that rounding must survive
//   * screen metrics are queried once and cached (:1153, :1182-1184); a display
//     change mid-run is NOT picked up, exactly like the oracle
//   * update_fov is compare-and-skip: no region rebuild, no source churn unless the
//     size actually changed (:1215-1219)
//   * capture() returns nullopt instead of throwing when there is no new frame
//     (:1198-1199, :1207-1208) or when the backend errors (:1210-1212)
//
// Backend mapping: the oracle's "bettercam" (a DXGI-duplication wrapper) is
// implemented by payload/capture/dxgi.cpp; "mss" (GDI-based) by gdi.cpp. The
// backend-selection and fallback logic lives here, as in the oracle's _init.

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace clarity::payload::capture {

// One BGRA8 frame, row-major. The oracle's backends hand the pipeline an array and it
// slices [:, :, :3] (:1201) - a numpy *view*, not a copy - so the de-alpha step belongs in
// preprocess, not capture. Keeping the alpha byte here removes a whole-frame copy and
// matches the oracle's cost model.
struct Frame {
    int width = 0;
    int height = 0;
    int stride = 0;                   // bytes per row (width * 4)
    std::vector<std::uint8_t> bgra;   // B,G,R,A per pixel

    const std::uint8_t* row(int y) const {
        return bgra.data() + static_cast<std::size_t>(y) * stride;
    }
};

// (left, top, right, bottom) - the oracle's _region tuple order (:1188).
struct Region {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;

    int width() const { return right - left; }    // the oracle's grab width (:1197)
    int height() const { return bottom - top; }
    bool operator==(const Region&) const = default;
};

// Backend seam behind Capture: bettercam and mss equivalents. grab returns nullopt
// when there is no new frame and is allowed to throw (Capture converts that into the
// oracle's "[Capture] Error" + nullopt path, :1210-1212). release() is the oracle's
// bettercam .release() / mss .close() (:1221-1230).
class FrameSource {
public:
    virtual ~FrameSource() = default;
    virtual std::optional<Frame> grab(const Region& region) = 0;
    virtual void release() = 0;
};

// Screen-size seam: GetSystemMetrics(0)/(1) in production (:1183-1184), injected in
// tests. Returns (width, height) of the primary display.
using ScreenSizeFn = std::function<std::pair<int, int>()>;

class Capture {
public:
    // Test/dependency seams. Every default reproduces the oracle: real DXGI and GDI
    // backends, core::console_alert for the fallback pop-up, stdout for "[Capture]"
    // lines. They are constructor parameters because _init() runs there and the
    // fallback alert fires inside it (:1168-1176).
    struct Options {
        ScreenSizeFn screen_size;  // empty -> GetSystemMetrics (oracle :1183-1184)
        std::function<std::unique_ptr<FrameSource>()> bettercam;  // empty -> dxgi.cpp
        std::function<std::unique_ptr<FrameSource>()> mss;        // empty -> gdi.cpp
        std::function<void(const std::string&, const std::vector<std::string>&)> alert;
        std::function<void(const std::string&)> log;              // oracle print()
    };

    // oracle __init__(fov_size=320, backend="mss") (:1149); the runtime passes the
    // config values (main.py:2257). Options is port-only plumbing.
    explicit Capture(int fov_size = 320, std::string backend = "mss",
                     Options options = {});

    ~Capture();  // close(), so a dropped Capture cannot leak the source

    Capture(const Capture&) = delete;
    Capture& operator=(const Capture&) = delete;

    // oracle capture() (:1193-1213). nullopt on: no new frame, backend error, or an
    // unknown backend string (the oracle falls through to `return None`, :1213).
    std::optional<Frame> capture();

    // oracle get_region (:1190-1191).
    const Region& get_region() const { return region_; }

    // oracle update_fov (:1215-1219).
    void update_fov(int size);

    // oracle close (:1221-1230).
    void close();

    int fov_size() const { return fov_size_; }
    const std::string& backend() const { return backend_; }

private:
    void init();            // oracle _init (:1158-1179)
    void update_region();   // oracle _update_region (:1181-1188)

    int fov_size_;
    std::string backend_;
    Options opts_;
    bool screen_cached_ = false;   // self._screen cache (:1153)
    int screen_w_ = 0;
    int screen_h_ = 0;
    Region region_{};
    std::unique_ptr<FrameSource> source_;
};

}  // namespace clarity::payload::capture
