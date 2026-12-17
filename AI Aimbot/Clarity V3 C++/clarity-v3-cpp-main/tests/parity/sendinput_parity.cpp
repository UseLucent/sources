// Parity test: the exact INPUT structs the SendInput backend emits.
//
// The oracle fixture was produced by swapping user32!SendInput for a recorder, so this
// asserts byte-for-byte what reaches the API - including the quirk that click() carries
// the previous move's dx/dy because the buffer is reused and never cleared.

#include "check.h"
#include "core/crypto.h"
#include "parity/fixture_io.h"
#include "payload/input/sendinput.h"

#include <windows.h>

#include <nlohmann/json.hpp>

#include <cstring>
#include <string>
#include <vector>

namespace {
using nlohmann::json;
using clarity::fixture::load_text;
using clarity::payload::input::SendInputBackend;

std::vector<std::string> g_calls;

void record(INPUT* buffer, int size) {
    g_calls.push_back(clarity::core::crypto::to_hex(clarity::core::crypto::byte_span(
        reinterpret_cast<const std::uint8_t*>(buffer), static_cast<std::size_t>(size))));
}

}  // namespace

int run();

int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    const auto f = json::parse(load_text("sendinput"));

    // the struct must be the same size the oracle marshals, or SendInput would read
    // past/garbage
    CHECK_EQ(static_cast<std::size_t>(sizeof(INPUT)), f.at("sizeof_input").get<std::size_t>());

    // flag constants must match
    CHECK_EQ(static_cast<unsigned long>(INPUT_MOUSE), f.at("fields").at("input_mouse").get<unsigned long>());
    CHECK_EQ(static_cast<unsigned long>(MOUSEEVENTF_MOVE), f.at("fields").at("mouseeventf_move").get<unsigned long>());
    CHECK_EQ(static_cast<unsigned long>(MOUSEEVENTF_LEFTDOWN), f.at("fields").at("leftdown").get<unsigned long>());
    CHECK_EQ(static_cast<unsigned long>(MOUSEEVENTF_LEFTUP), f.at("fields").at("leftup").get<unsigned long>());
    CHECK_EQ(static_cast<unsigned long>(MOUSEEVENTF_RIGHTDOWN), f.at("fields").at("rightdown").get<unsigned long>());
    CHECK_EQ(static_cast<unsigned long>(MOUSEEVENTF_RIGHTUP), f.at("fields").at("rightup").get<unsigned long>());

    SendInputBackend backend([](UINT, LPINPUT in, int size) -> UINT {
        record(const_cast<INPUT*>(in), size);
        return 1;
    });

    for (const auto& step : f.at("steps")) {
        const std::string kind = step.at(0).get<std::string>();
        if (kind == "move") {
            backend.move(step.at(1).get<int>(), step.at(2).get<int>());
        } else {
            backend.click(step.at(1).get<std::string>());
        }
    }

    const auto& want = f.at("calls_hex");
    CHECK_EQ(g_calls.size(), want.size());
    for (std::size_t i = 0; i < g_calls.size() && i < want.size(); ++i) {
        CHECK_MSG(g_calls[i] == want[i].get<std::string>(),
                  "call " + std::to_string(i) + " differs\n    got  " + g_calls[i] +
                      "\n    want " + want[i].get<std::string>());
    }

    // --- the quirks, asserted directly so a "cleanup" cannot silently undo them ---
    g_calls.clear();
    backend.move(5, 3);
    backend.move(0, 0);              // sends nothing
    CHECK_EQ(g_calls.size(), 1u);
    backend.click("middle");         // unknown button: nothing
    CHECK_EQ(g_calls.size(), 1u);
    CHECK(backend.is_available());
    backend.reset();                 // no-op, and must not emit
    CHECK_EQ(g_calls.size(), 1u);

    // a click after a move keeps that move's dx/dy
    g_calls.clear();
    backend.move(-4, 6);
    backend.click("left");
    CHECK_EQ(g_calls.size(), 3u);    // move + down + up
    if (g_calls.size() == 3) {
        // dx = -4, dy = 6 at byte offset 8 / 12 of the reused buffer
        CHECK_EQ(g_calls[1].substr(16, 8), std::string("fcffffff"));
        CHECK_EQ(g_calls[1].substr(24, 8), std::string("06000000"));
        CHECK_EQ(g_calls[2].substr(16, 8), std::string("fcffffff"));
    }

    return clarity::check::finish("sendinput_parity");
}
