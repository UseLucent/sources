// Adapter pick parity (E1 completion).
//
// Machine-dependent by nature: the fixture records what the oracle's DXGI walk returns here.
// The C++ asserts the same adapter is chosen and that the result is structurally sane.

#include "check.h"
#include "core/dxgi.h"
#include "parity/fixture_io.h"

#include <nlohmann/json.hpp>

#include <string>

int run();

int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    const auto f = nlohmann::json::parse(clarity::fixture::load_text("adapter_pick"));

    const auto pick = clarity::core::pick_dml_adapter();

    CHECK(pick.index >= 0);
    CHECK(!pick.name.empty());

    // same adapter as the oracle on this machine
    CHECK_MSG(pick.index == f.at("index").get<int>(),
              "adapter index " + std::to_string(pick.index) + " vs oracle " +
                  f.at("index").dump());
    CHECK_MSG(pick.name == f.at("name").get<std::string>(),
              "adapter name \"" + pick.name + "\" vs oracle " + f.at("name").dump());

    // a software renderer must never win
    std::string lower = pick.name;
    for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    CHECK(lower.find("basic render") == std::string::npos);

    return clarity::check::finish("adapter_pick_parity");
}
