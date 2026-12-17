// Timing and edge-latch invariants.

#include "check.h"
#include "core/edge.h"
#include "core/timing.h"

#include <thread>

int run();

int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    using namespace clarity::core;

    // --- latch fires once per press, re-arms on release ----------------------
    {
        EdgeLatch latch;
        CHECK(!latch.pressed("menu", false));
        CHECK(latch.pressed("menu", true));      // press
        CHECK(!latch.pressed("menu", true));     // still held
        CHECK(!latch.pressed("menu", true));
        CHECK(!latch.pressed("menu", false));    // release re-arms
        CHECK(latch.pressed("menu", true));      // next press fires again
        // keys are independent
        CHECK(latch.pressed("panic", true));
        CHECK(!latch.pressed("panic", true));
        CHECK(latch.pressed("menu", true) == false);   // menu is still held
        latch.clear();
        CHECK(latch.pressed("menu", true));
    }

    // --- timing --------------------------------------------------------------
    {
        const auto t0 = timing::Clock::now();
        timing::sleep_s(0.02);
        const double waited = timing::elapsed_s(t0);
        CHECK_MSG(waited >= 0.015, "sleep came back early: " + std::to_string(waited));
        CHECK_MSG(waited < 0.5, "sleep overshot badly: " + std::to_string(waited));

        // sleep_s(0) must return promptly rather than block
        const auto t1 = timing::Clock::now();
        timing::sleep_s(0.0);
        CHECK(timing::elapsed_s(t1) < 0.1);

        // negative clamps to zero
        const auto t2 = timing::Clock::now();
        timing::sleep_s(-1.0);
        CHECK(timing::elapsed_s(t2) < 0.1);

        // now_s is monotonic and sane
        const double a = timing::now_s();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        CHECK(timing::now_s() > a);
    }

    // --- timer period RAII ---------------------------------------------------
    {
        {
            timing::ScopedTimerPeriod period;
            CHECK(period.raised());
        }
        // nested is legal and must not throw
        {
            timing::ScopedTimerPeriod outer;
            timing::ScopedTimerPeriod inner;
            CHECK(outer.raised());
            CHECK(inner.raised());
        }
    }

    return clarity::check::finish("timing_edge");
}
