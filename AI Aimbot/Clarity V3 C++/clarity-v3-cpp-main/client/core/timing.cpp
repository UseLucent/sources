#include "core/timing.h"

#include <windows.h>
#include <timeapi.h>

#include <cmath>


namespace clarity::core::timing {

double now_s() {
    return std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
}

double elapsed_s(Clock::time_point since) {
    return std::chrono::duration<double>(Clock::now() - since).count();
}

void sleep_s(double seconds) {
    const double ms = std::ceil(seconds * 1000.0);
    Sleep(static_cast<DWORD>(ms < 0 ? 0 : ms));
}

ScopedTimerPeriod::ScopedTimerPeriod() {
    raised_ = (timeBeginPeriod(1) == TIMERR_NOERROR);
}

ScopedTimerPeriod::~ScopedTimerPeriod() {
    if (raised_) timeEndPeriod(1);
}

}  // namespace clarity::core::timing
