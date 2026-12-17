// C2 invariant tests for the capture port. Capture is hardware, so there is no oracle
// fixture (HANDOFF.md §4); these tests pin the oracle's *logic* instead, with the
// screen metrics and the frame source injected.
//
// Every block cites the oracle line it pins. The worker tests mirror the runtime's
// environment: main.py:2245-2252 raises the sleep granularity to 1 ms for the whole
// process, and the worker's sleeps are written against that guarantee (:1261).

#include "check.h"

#include "core/config.h"
#include "payload/capture/capture.h"
#include "payload/capture/worker.h"

#include <windows.h>
#include <timeapi.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace clarity::payload::capture;

namespace {

// stands in for the runtime's timeBeginPeriod(1) (oracle main.py:2245-2252)
struct ScopedTimerGranularity {
    ScopedTimerGranularity() { timeBeginPeriod(1); }
    ~ScopedTimerGranularity() { timeEndPeriod(1); }
};

// observation state, owned by the test so it survives source destruction
// (Capture::close deletes the source; the stats must not die with it)
struct SourceStats {
    Region last_region{};
    int grabs = 0;
    int emitted = 0;
    int released = 0;
};

// fake backend: scripted frames / stalled / throwing, records grabs
class FakeSource : public FrameSource {
public:
    enum class Mode { Frames, Stalled, Throwing };

    FakeSource(Mode mode, std::shared_ptr<SourceStats> stats)
        : mode_(mode), stats_(std::move(stats)) {}

    std::optional<Frame> grab(const Region& region) override {
        if (stats_) {
            stats_->last_region = region;
            ++stats_->grabs;
        }
        switch (mode_) {
            case Mode::Frames: {
                Frame frame;
                frame.width = region.width();
                frame.height = region.height();
                frame.stride = frame.width * 4;
                frame.bgra.resize(static_cast<std::size_t>(frame.stride) * frame.height);
                for (std::size_t i = 0; i < frame.bgra.size(); ++i) {
                    frame.bgra[i] =
                        static_cast<std::uint8_t>((i * 31 + (i % 4) * 17) & 0xFF);
                }
                int emitted = 0;
                if (stats_) emitted = ++stats_->emitted;
                // stamp the emit counter into byte 0: later publishes differ there,
                // so the immutability test below would catch a mutated snapshot
                frame.bgra[0] = static_cast<std::uint8_t>(emitted & 0xFF);
                return frame;
            }
            case Mode::Stalled:
                return std::nullopt;
            case Mode::Throwing:
                throw std::runtime_error("boom2");
        }
        return std::nullopt;
    }

    void release() override {
        if (stats_) ++stats_->released;
    }

private:
    Mode mode_;
    std::shared_ptr<SourceStats> stats_;
};

// Options wired to fakes owned by the Capture; the test observes through `stats`
// and `created` (set to whichever source the slot actually built).
Capture::Options make_options(std::pair<int, int> screen, int* metrics_calls,
                              std::shared_ptr<SourceStats> stats,
                              const std::shared_ptr<FakeSource* >& created,
                              FakeSource::Mode mode = FakeSource::Mode::Frames) {
    Capture::Options opts;
    opts.screen_size = [screen, metrics_calls] {
        if (metrics_calls) ++*metrics_calls;
        return screen;
    };
    opts.mss = [stats, created, mode]() -> std::unique_ptr<FrameSource> {
        auto src = std::make_unique<FakeSource>(mode, stats);
        if (created) *created = src.get();
        return src;
    };
    opts.log = [](const std::string&) {};  // keep test output clean
    return opts;
}

double seconds_since(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

}  // namespace

int run();
int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    // --- region maths (oracle _update_region :1181-1188) ------------------------
    {
        int metrics_calls = 0;
        Capture cap(480, "mss", make_options({1920, 1080}, &metrics_calls, nullptr, nullptr));
        // cx=960, cy=540, half=240 -> centred square, side == fov
        CHECK_EQ(cap.get_region().left, 720);
        CHECK_EQ(cap.get_region().top, 300);
        CHECK_EQ(cap.get_region().right, 1200);
        CHECK_EQ(cap.get_region().bottom, 780);
        CHECK_EQ(cap.get_region().width(), 480);
        CHECK_EQ(cap.get_region().height(), 480);
        CHECK_EQ(metrics_calls, 1);            // screen cached once (:1153)

        cap.update_fov(240);                   // :1215-1219
        CHECK_EQ(metrics_calls, 1);            // still cached - no refetch on fov change
        CHECK_EQ(cap.get_region().left, 840);
        CHECK_EQ(cap.get_region().top, 420);
        CHECK_EQ(cap.get_region().right, 1080);
        CHECK_EQ(cap.get_region().bottom, 660);

        cap.update_fov(240);                   // same size: compare-and-skip
        CHECK_EQ(cap.get_region().left, 840);  // region untouched
        CHECK_EQ(metrics_calls, 1);
    }

    // --- odd fov_size: side = 2 * (fov // 2) (oracle :1187-1188) ----------------
    {
        // odd screen too: 1366//2=683, 768//2=384
        Capture cap(481, "mss", make_options({1366, 768}, nullptr, nullptr, nullptr));
        CHECK_EQ(cap.get_region().left, 683 - 240);
        CHECK_EQ(cap.get_region().top, 384 - 240);
        CHECK_EQ(cap.get_region().right, 683 + 240);
        CHECK_EQ(cap.get_region().bottom, 384 + 240);
        CHECK_EQ(cap.get_region().width(), 480);    // NOT 481 - oracle parity
        CHECK_EQ(cap.get_region().height(), 480);
    }
    {
        Capture cap(7, "mss", make_options({100, 100}, nullptr, nullptr, nullptr));
        // half = 3 -> 6x6 frame from a 100x100 screen
        CHECK_EQ(cap.get_region().width(), 6);
        CHECK_EQ(cap.get_region().height(), 6);
        CHECK_EQ(cap.get_region().left, 50 - 3);
        CHECK_EQ(cap.get_region().top, 50 - 3);
    }
    {
        Capture cap(321, "mss", make_options({2560, 1440}, nullptr, nullptr, nullptr));
        CHECK_EQ(cap.get_region().width(), 320);
        CHECK_EQ(cap.get_region().height(), 320);
        CHECK_EQ(cap.get_region().left, 1280 - 160);
        CHECK_EQ(cap.get_region().top, 720 - 160);
    }

    // --- frame dims + layout through the source (oracle :1195-1209) -------------
    {
        auto stats = std::make_shared<SourceStats>();
        std::shared_ptr<FakeSource*> created;
        Capture cap(240, "mss", make_options({1920, 1080}, nullptr, stats, created));
        const auto frame = cap.capture();
        CHECK(frame.has_value());
        CHECK_EQ(frame->width, 240);
        CHECK_EQ(frame->height, 240);
        CHECK_EQ(frame->stride, 240 * 4);
        CHECK_EQ(frame->bgra.size(), static_cast<std::size_t>(240 * 4) * 240);
        // the source must receive the region verbatim (the oracle passes it through)
        CHECK_EQ(stats->grabs, 1);
        CHECK(stats->last_region == cap.get_region());
        // row-major BGRA: spot-check the generator pattern at known indices
        // (byte 0 carries the emit counter, see FakeSource)
        for (std::size_t i : {std::size_t{3}, std::size_t{4}, std::size_t{5},
                              std::size_t{720 * 4 + 5}, frame->bgra.size() - 1}) {
            const std::uint8_t want =
                static_cast<std::uint8_t>((i * 31 + (i % 4) * 17) & 0xFF);
            CHECK_MSG(frame->bgra[i] == want,
                      "layout mismatch at index " + std::to_string(i));
        }
    }

    // --- backend fallback with the loud warning (oracle _init :1158-1179) -------
    {
        auto stats = std::make_shared<SourceStats>();
        std::shared_ptr<FakeSource*> created = std::make_shared<FakeSource*>(nullptr);
        Capture::Options opts = make_options({1920, 1080}, nullptr, stats, created);
        std::string alert_title;
        std::vector<std::string> alert_lines;
        opts.alert = [&](const std::string& t, const std::vector<std::string>& l) {
            alert_title = t;
            alert_lines = l;
        };
        std::string logged;
        opts.log = [&](const std::string& s) { logged = s; };
        opts.bettercam = []() -> std::unique_ptr<FrameSource> {
            throw std::runtime_error("boom");
        };

        Capture cap(120, "bettercam", std::move(opts));
        CHECK_EQ(cap.backend(), "mss");        // :1178 - fallback recorded
        CHECK(*created != nullptr);            // the mss slot really was built
        const auto frame = cap.capture();      // now served by the mss slot
        CHECK(frame.has_value());
        CHECK_EQ(frame->width, 120);
        CHECK_EQ(stats->grabs, 1);
        CHECK_EQ(logged,
                 "[Capture] bettercam failed: boom, falling back to mss");  // :1167
        // the pop-up the user must not miss (:1168-1176)
        CHECK_EQ(alert_title, "CLARITY - SLOW CAPTURE FALLBACK (mss)");
        CHECK_EQ(alert_lines.size(), static_cast<std::size_t>(7));
        if (alert_lines.size() == 7) {
            CHECK_EQ(alert_lines[0],
                     "bettercam (DXGI) capture failed and the loop fell back to mss.");
            CHECK_EQ(alert_lines[1],
                     "mss is 3-5x SLOWER - expect a big detection-FPS drop.");
            CHECK_EQ(alert_lines[2], "");
            CHECK_EQ(alert_lines[3], "Error: boom");
            CHECK_EQ(alert_lines[4], "");
            CHECK_EQ(alert_lines[5],
                     "Fix: update GPU drivers / run the game in borderless windowed,");
            CHECK_EQ(alert_lines[6], "then restart Clarity.");
        }
    }

    // --- unknown backend string: silent no-source, capture() -> nullopt (:1213) -
    {
        Capture cap(64, "doesnotexist", make_options({1920, 1080}, nullptr, nullptr, nullptr));
        CHECK(!cap.capture().has_value());
    }

    // --- error path: source throws -> "[Capture] Error" + nullopt (:1210-1212) --
    {
        auto stats = std::make_shared<SourceStats>();
        Capture::Options opts =
            make_options({1920, 1080}, nullptr, stats, nullptr, FakeSource::Mode::Throwing);
        std::string logged;
        opts.log = [&](const std::string& s) { logged = s; };
        Capture cap(64, "mss", std::move(opts));
        CHECK(!cap.capture().has_value());
        CHECK_EQ(logged, "[Capture] Error: boom2");
    }

    // --- close() releases the source once (oracle :1221-1230) -------------------
    {
        auto stats = std::make_shared<SourceStats>();
        Capture cap(64, "mss", make_options({1920, 1080}, nullptr, stats, nullptr));
        (void)cap.capture();
        cap.close();
        CHECK_EQ(stats->released, 1);
        CHECK_EQ(stats->grabs, 1);
        cap.close();                           // idempotent (oracle :1222 guards)
        CHECK_EQ(stats->released, 1);
    }

    // --- worker: publishes (seq, frame) and paces to capture_fps (:1249-1272) ---
    {
        ScopedTimerGranularity timer;          // oracle main.py:2245-2252
        auto stats = std::make_shared<SourceStats>();
        Capture cap(64, "mss", make_options({1920, 1080}, nullptr, stats, nullptr));
        clarity::core::ConfigManager cfg("no-such-config-file.json");
        cfg.get().capture_fps = 60;            // pace target
        cfg.get().fov_size = 64;               // pin: a fresh ConfigManager defaults
                                               // to 480 and update_fov would (correctly)
                                               // rebuild the region to it

        CaptureWorker worker(cap, cfg);
        worker.start();

        // consume WITHOUT sleeping (the consumer never paces, :1234-1238): the
        // wait is on the condvar for a new seq, not a pacing sleep. The worker
        // must hold the rate near 60 fps even though the source is instant.
        const auto t0 = std::chrono::steady_clock::now();
        std::uint64_t last_seq = 0;
        int publishes = 0;
        while (seconds_since(t0) < 0.6) {
            const auto [seq, frame] = worker.wait_frame(last_seq, 0.05);
            if (seq != last_seq) {
                CHECK_MSG(seq == last_seq + 1, "seq must advance by exactly 1");
                CHECK(frame != nullptr);
                CHECK_EQ(frame->width, 64);
                last_seq = seq;
                ++publishes;
            }
        }
        worker.stop();
        // 60 fps over 0.6 s ~= 36 publishes; generous bounds for a busy test box
        CHECK_MSG(publishes >= 20, "worker paces BELOW configured fps: " +
                                       std::to_string(publishes));
        CHECK_MSG(publishes <= 48, "worker paces ABOVE configured fps: " +
                                       std::to_string(publishes));
    }

    // --- stalled capture: wait_frame times out instead of blocking (HANDOFF) ----
    {
        auto stats = std::make_shared<SourceStats>();
        Capture::Options opts =
            make_options({1920, 1080}, nullptr, stats, nullptr, FakeSource::Mode::Stalled);
        Capture cap(64, "mss", std::move(opts));
        clarity::core::ConfigManager cfg("no-such-config-file.json");

        CaptureWorker worker(cap, cfg);
        worker.start();

        const auto t0 = std::chrono::steady_clock::now();
        const auto [seq, frame] = worker.wait_frame(0, 0.1);
        const double waited = seconds_since(t0);
        CHECK_EQ(seq, 0);                      // nothing ever published
        CHECK(frame == nullptr);
        CHECK_MSG(waited < 1.5, "wait_frame must time out, not hang");
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const auto [seq2, frame2] = worker.wait_frame(0, 0.1);
        CHECK_EQ(seq2, 0);                     // still nothing
        CHECK(frame2 == nullptr);
        worker.stop();
    }

    // --- stop() wakes a blocked waiter (oracle :1281-1284) ----------------------
    {
        auto stats = std::make_shared<SourceStats>();
        Capture::Options opts =
            make_options({1920, 1080}, nullptr, stats, nullptr, FakeSource::Mode::Stalled);
        Capture cap(64, "mss", std::move(opts));
        clarity::core::ConfigManager cfg("no-such-config-file.json");

        CaptureWorker worker(cap, cfg);
        worker.start();

        std::atomic<bool> woke{false};
        std::thread waiter([&] {
            (void)worker.wait_frame(0, 5.0);   // would block 5 s if stop() slept
            woke.store(true);
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        const auto t0 = std::chrono::steady_clock::now();
        worker.stop();
        waiter.join();
        CHECK(woke.load());
        CHECK_MSG(seconds_since(t0) < 2.0, "stop() must wake waiters immediately");
    }

    // --- published frames are immutable snapshots (worker handoff contract) -----
    {
        ScopedTimerGranularity timer;
        auto stats = std::make_shared<SourceStats>();
        Capture cap(32, "mss", make_options({1920, 1080}, nullptr, stats, nullptr));
        clarity::core::ConfigManager cfg("no-such-config-file.json");
        cfg.get().capture_fps = 500;           // fast publishes
        cfg.get().fov_size = 32;               // keep the region at the cap's fov

        CaptureWorker worker(cap, cfg);
        worker.start();
        const auto [seq, frame] = worker.wait_frame(0, 0.5);
        CHECK(seq > 0);
        CHECK(frame != nullptr);
        const std::uint8_t stamp = frame->bgra[0];   // emit counter at publish time
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        CHECK_MSG(stats->emitted > 1, "fixture must publish more than once");
        // the snapshot we hold must not have been mutated by later publishes:
        // newer frames carry a higher counter, this one must keep its own
        CHECK_EQ(frame->bgra[0], stamp);
        worker.stop();
    }

    return clarity::check::finish("capture_invariants");
}
