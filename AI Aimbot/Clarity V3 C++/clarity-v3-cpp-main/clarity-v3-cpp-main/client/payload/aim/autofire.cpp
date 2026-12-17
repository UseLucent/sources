#include "payload/aim/autofire.h"

namespace clarity::payload::aim {

bool Autofire::update(bool on_target, bool enabled, bool held, bool auto_mode, double settle_s,
                      double pump_s, double now_s) {
    // oracle main.py:1681-1684: not armed -> drop the entry and the fired flag
    if (!enabled || !held) {
        in_box_ = false;
        fired_ = false;
        return false;
    }

    // oracle main.py:1686-1690
    if (!on_target) {
        in_box_ = false;
        fired_ = false;
        return false;
    }

    // oracle main.py:1692-1696: first frame inside -> arm and start the settle timer
    if (!in_box_) {
        in_box_ = true;
        fired_ = false;
        entry_time_ = now_s;
        return false;
    }

    // oracle main.py:1698-1702: held on target long enough -> fire once
    if (!fired_ && now_s - entry_time_ >= settle_s) {
        fired_ = true;
        last_shot_ = now_s;
        return true;
    }

    // oracle main.py:1704-1707: repeat fire while still on target
    if (fired_ && auto_mode && now_s - last_shot_ >= pump_s) {
        last_shot_ = now_s;
        return true;
    }

    return false;
}

void Autofire::reset() {
    in_box_ = false;
    fired_ = false;
    entry_time_ = 0.0;
    last_shot_ = 0.0;
}

}  // namespace clarity::payload::aim
