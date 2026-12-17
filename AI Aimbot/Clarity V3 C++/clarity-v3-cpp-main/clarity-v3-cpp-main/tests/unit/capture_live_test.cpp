// Live smoke test: the real DXGI ("bettercam") and GDI ("mss") backends against the
// actual desktop. Machine-dependent by nature; the dev box is the target platform.
// Prints measured grab rates - the numbers pasted into PROGRESS.md for the C2 gate
// comparison against the Python build (HANDOFF.md §4, PLAN.md §6 C2).
//
// This is also where a frame-size regression would surface live: the region maths
// tests use injected metrics; here the frames must match GetSystemMetrics exactly.

#include "check.h"

#include "core/config.h"
#include "payload/capture/capture.h"
#include "payload/capture/worker.h"

#include <windows.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>

using namespace clarity::payload::capture;

namespace {

double seconds_since(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

// grabs for up to `budget_s`, returns the measured rate; asserts frame geometry on
// every frame received
double rate_check(Capture& cap, double budget_s, int min_frames) {
    const Region region = cap.get_region();
    int frames = 0;
    int empty = 0;
    const auto t0 = std::chrono::steady_clock::now();
    while (seconds_since(t0) < budget_s) {
        auto frame = cap.capture();
        if (!frame) {
            ++empty;
            continue;
        }
        // the frame must be the region, every time (oracle :1195-1209)
        CHECK_EQ(frame->width, region.width());
        CHECK_EQ(frame->height, region.height());
        CHECK_EQ(frame->stride, frame->width * 4);
        CHECK_EQ(frame->bgra.size(),
                 static_cast<std::size_t>(frame->stride) * frame->height);
        ++frames;
    }
    const double dt = seconds_since(t0);
    const double rate = frames / dt;
    std::printf("  [%s] %d frames (+%d empty) in %.2fs -> %.1f fps "
                "(region %dx%d at %d,%d)\n",
                cap.backend().c_str(), frames, empty, dt, rate,
                region.width(), region.height(), region.left, region.top);
    CHECK_MSG(frames >= min_frames, "too few frames for " + cap.backend());
    return rate;
}

}  // namespace

int run();
int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    // --- environment probe -------------------------------------------------------
    // The live backends need an accessible interactive desktop. On a locked
    // workstation or a headless service session, GDI BitBlt fails and Desktop
    // Duplication returns E_ACCESSDENIED - environmental, not a code property.
    // Skip (exit 0) with a clear line instead of failing the suite; the invariants
    // test (unit_capture_test) carries the logic coverage either way.
    {
        Capture probe(64, "mss");
        bool any_frame = false;
        for (int i = 0; i < 10 && !any_frame; ++i) {
            if (probe.capture().has_value()) any_frame = true;
            Sleep(20);
        }
        probe.close();
        if (!any_frame) {
            std::printf("SKIP capture_live: no accessible desktop (locked session or "
                        "display off?) - GDI probe produced no frame\n");
            return 0;
        }
    }

    // --- real "bettercam" slot (Desktop Duplication) ----------------------------
    {
        Capture cap(240, "bettercam");
        std::printf("backend after init: %s\n", cap.backend().c_str());
        // init falls back to mss on failure (oracle :1166-1179) - both outcomes are
        // legal here; either way the slot must produce correct frames
        rate_check(cap, 1.0, 1);
        cap.close();
    }

    // --- real "mss" slot (GDI BitBlt) -------------------------------------------
    {
        Capture cap(128, "mss");
        CHECK_EQ(cap.backend(), "mss");
        rate_check(cap, 1.0, 1);
        cap.close();
    }

    // --- worker end-to-end on the real backend ----------------------------------
    {
        Capture cap(240, "bettercam");
        clarity::core::ConfigManager cfg("no-such-config-file.json");
        cfg.get().capture_fps = 144;           // the shipped default
        cfg.get().fov_size = 240;              // pin the region: a fresh ConfigManager
                                               // defaults to 480 and update_fov would
                                               // (correctly) rebuild the region to it

        CaptureWorker worker(cap, cfg);
        worker.start();

        const auto t0 = std::chrono::steady_clock::now();
        std::uint64_t last_seq = 0;
        while (seconds_since(t0) < 1.0) {
            const auto [seq, frame] = worker.wait_frame(last_seq, 0.5);
            if (seq != last_seq) {
                CHECK(frame != nullptr);
                CHECK_EQ(frame->width, 240);
                CHECK_EQ(frame->height, 240);
                last_seq = seq;
            }
        }
        worker.stop();
        // published count follows real screen-change rate (None-on-unchanged,
        // oracle :1203-1205) - informative, not asserted
        std::printf("  [worker@144fps] published %llu seq in 1.0s\n",
                    static_cast<unsigned long long>(last_seq));
    }

    return clarity::check::finish("capture_live");
}
