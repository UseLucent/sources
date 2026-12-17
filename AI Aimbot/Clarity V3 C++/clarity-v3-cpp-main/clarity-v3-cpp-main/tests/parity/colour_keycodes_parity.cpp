// Parity test: colour parsing + key table against the oracle.
//
// Both are pure tables, so this is exhaustive rather than sampled: every table entry the
// oracle defines must exist with the same code, and every parse case must produce the
// oracle's recorded result.

#include "check.h"
#include "core/colour.h"
#include "core/keycodes.h"
#include "parity/fixture_io.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <string>

namespace {

using nlohmann::json;

json load_json(const char* name) {
    return json::parse(clarity::fixture::load_text(name));
}

}  // namespace

int run();

int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    using namespace clarity::core;

    // --- colour --------------------------------------------------------------
    {
        const auto f = load_json("colour_bgr");
        const auto& cases = f.at("cases");
        const auto& expected = f.at("expected");
        CHECK_EQ(cases.size(), expected.size());

        for (std::size_t i = 0; i < cases.size(); ++i) {
            const std::string input = cases[i].get<std::string>();
            const auto want = expected[i];
            const auto got = hex_to_bgr(input);
            CHECK_MSG(got[0] == want[0].get<int>() && got[1] == want[1].get<int>() &&
                          got[2] == want[2].get<int>(),
                      "\"" + input + "\" -> (" + std::to_string(got[0]) + "," +
                          std::to_string(got[1]) + "," + std::to_string(got[2]) +
                          ") want (" + want.dump() + ")");
        }

        // the known-good value: #6B00E8 is (232,0,107) in BGR, i.e. b=232 g=0 r=107
        const auto v = hex_to_bgr("#6B00E8");
        CHECK_EQ(static_cast<int>(v[0]), 232);
        CHECK_EQ(static_cast<int>(v[1]), 0);
        CHECK_EQ(static_cast<int>(v[2]), 107);

        // a custom fallback is honoured
        const auto fb = hex_to_bgr("nonsense", Bgr{1, 2, 3});
        CHECK_EQ(static_cast<int>(fb[0]), 1);
        CHECK_EQ(static_cast<int>(fb[1]), 2);
        CHECK_EQ(static_cast<int>(fb[2]), 3);
    }

    // --- hex int parsing (python int(x, 16) semantics) -----------------------
    {
        int v = 0;
        CHECK(parse_hex_int("ff", v) && v == 255);
        CHECK(parse_hex_int("FF", v) && v == 255);
        CHECK(parse_hex_int(" 1a ", v) && v == 26);
        CHECK(parse_hex_int("0x1a", v) && v == 26);
        CHECK(parse_hex_int("+10", v) && v == 16);
        CHECK(parse_hex_int("-10", v) && v == -16);
        CHECK(!parse_hex_int("", v));
        CHECK(!parse_hex_int("gg", v));
        CHECK(!parse_hex_int("1g", v));
    }

    // --- key table -----------------------------------------------------------
    {
        const auto f = load_json("keycodes_vk");
        const auto& table = f.at("table");

        // every oracle entry present with the same code
        for (auto it = table.begin(); it != table.end(); ++it) {
            const auto vk = vk_for_name(it.key());
            CHECK_MSG(vk.has_value() && *vk == it.value().get<int>(),
                      "key \"" + it.key() + "\" -> " +
                          (vk ? std::to_string(*vk) : "missing") + " want " +
                          it.value().dump());
        }

        // no extra keys we invented
        const auto& ours = vk_table();
        for (const auto& [name, vk] : ours) {
            (void)vk;
            CHECK_MSG(table.contains(name),
                      "extra key we do not have in the oracle: " + name);
        }

        // normalisation: case and whitespace are ignored, exactly as key_held does
        const auto lookup = f.at("lookup_cases");
        const auto& want = f.at("lookup_expected");
        for (std::size_t i = 0; i < lookup.size(); ++i) {
            const std::string name = lookup[i].get<std::string>();
            const auto got = vk_for_name(name);
            const bool want_present = !want[i].is_null();
            CHECK_MSG(got.has_value() == want_present,
                      "\"" + name + "\": presence mismatch (want " +
                          (want_present ? "found" : "absent") + ")");
            if (want_present && got) {
                // the oracle strips whitespace *inside* the name too ("caps lock")
                CHECK_MSG(*got == want[i].get<int>(),
                          "\"" + name + "\" -> " + std::to_string(*got) + " want " +
                              want[i].dump());
            }
        }

        // mouse-name set matches the oracle's exactly
        const auto& mouse = f.at("mouse_names");
        for (const auto& n : mouse) {
            CHECK_MSG(is_mouse_hotkey(n.get<std::string>()),
                      "oracle mouse name not recognised: " + n.dump());
        }
        CHECK(!is_mouse_hotkey("capslock"));
        CHECK(!is_mouse_hotkey(""));
    }

    // --- hotkey_held gating --------------------------------------------------
    {
        // never held for empty / none, regardless of live keyboard state
        CHECK_EQ(hotkey_held(""), false);
        CHECK_EQ(hotkey_held("none"), false);
        CHECK_EQ(hotkey_held("NONE"), false);
        // mouse names route to the mouse path (still not held without a real press)
        CHECK_EQ(mouse_held("notabutton"), false);
    }

    return clarity::check::finish("colour_keycodes_parity");
}
