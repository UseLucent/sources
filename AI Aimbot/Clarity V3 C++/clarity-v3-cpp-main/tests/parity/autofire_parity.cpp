// Parity test: the click state machine.
//
// Mirrors the oracle's Triggerbot.update() step for step: arming, the settle delay, one
// shot per entry in semi mode, the pump interval in auto mode, and disarming.

#include "check.h"
#include "parity/fixture_io.h"
#include "payload/aim/autofire.h"

#include <nlohmann/json.hpp>

#include <string>

namespace {
using nlohmann::json;
using clarity::fixture::load_text;
}  // namespace

int run();

int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    using namespace clarity::payload::aim;

    const auto f = json::parse(load_text("autofire"));
    const double settle = f.at("settle_s").get<double>();
    const double pump = f.at("pump_s").get<double>();

    const auto& steps = f.at("steps");
    const auto& want = f.at("fired");
    CHECK_EQ(steps.size(), want.size());

    Autofire af;

    for (std::size_t i = 0; i < steps.size(); ++i) {
        const auto& s = steps[i];
        const double now = s.at(0).get<double>();
        const bool on_target = s.at(1).get<bool>();
        const bool enabled = s.at(2).get<bool>();
        const bool held = s.at(3).get<bool>();
        const bool auto_mode = s.at(4).get<bool>();
        const std::string note = s.at(5).get<std::string>();

        const bool fired = af.update(on_target, enabled, held, auto_mode, settle, pump, now);
        CHECK_MSG(fired == want[i].get<bool>(),
                  "step " + std::to_string(i) + " (" + note + "): fired=" +
                      (fired ? "true" : "false") + " want " +
                      (want[i].get<bool>() ? "true" : "false"));
    }

    // invariant checks that the sequence alone does not make obvious
    af.reset();
    CHECK(!af.in_box());
    CHECK(!af.fired());

    return clarity::check::finish("autofire_parity");
}
