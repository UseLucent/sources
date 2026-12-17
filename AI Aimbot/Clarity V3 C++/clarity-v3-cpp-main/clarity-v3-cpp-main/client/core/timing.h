#pragma once
// Clock, sleep and timer-resolution helpers.
//
// The oracle's runtime raises the system timer to 1 ms for the whole process with
// timeBeginPeriod(1) (main.py:2245-2252) and every hot path is written against that
// guarantee; sleeps round up to whole milliseconds like python 3.10's time.sleep.
//
// Reported "current" time is a steady clock (perf_counter equivalent), never wall time.

#include <chrono>
#include <cstdint>

namespace clarity::core::timing {

using Clock = std::chrono::steady_clock;

double now_s();

// seconds between two clock points
double elapsed_s(Clock::time_point since);

// ceil-to-ms, matching python 3.10's time.sleep under 1 ms granularity
void sleep_s(double seconds);

// RAII for timeBeginPeriod(1)/timeEndPeriod(1); the oracle sets and clears these around
// the runtime loop (main.py:2248-2252, :2541-2544).
class ScopedTimerPeriod {
public:
    ScopedTimerPeriod();
    ~ScopedTimerPeriod();
    ScopedTimerPeriod(const ScopedTimerPeriod&) = delete;
    ScopedTimerPeriod& operator=(const ScopedTimerPeriod&) = delete;

    bool raised() const { return raised_; }

private:
    bool raised_ = false;
};

}  // namespace clarity::core::timing
