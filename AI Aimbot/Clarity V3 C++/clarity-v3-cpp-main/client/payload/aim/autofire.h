#pragma once
// Port of Triggerbot (oracle main.py:1672-1713).
//
// The oracle calls the input backend directly from update(); the port returns "fire" so the
// state machine is testable without an input backend. The click sequence is identical.
//
// `now_s` is passed in rather than read from a clock: the oracle uses perf_counter, and
// taking it as a parameter is the only way to fixture the timing branches.

namespace clarity::payload::aim {

class Autofire {
public:
    // Returns true when a shot should be emitted this tick.
    bool update(bool on_target, bool enabled, bool held, bool auto_mode, double settle_s,
                double pump_s, double now_s);

    void reset();

    bool in_box() const { return in_box_; }
    bool fired() const { return fired_; }

private:
    bool in_box_ = false;
    bool fired_ = false;
    double entry_time_ = 0.0;
    double last_shot_ = 0.0;
};

}  // namespace clarity::payload::aim
