// Raw-HID report bytes, reconnect throttling and the factory mapping.

#include "check.h"
#include "core/config.h"
#include "payload/input/factory.h"
#include "payload/input/rawhid.h"
#include "payload/input/sendinput.h"

#include <memory>
#include <string>
#include <vector>

namespace {

using namespace clarity::payload::input;

struct Observed {
    std::vector<std::vector<std::uint8_t>> writes;
    bool fail = false;
    bool open = true;
    int opens = 0;
    int closes = 0;
};

struct FakeHid final : HidDevice {
    Observed* o;
    explicit FakeHid(Observed* observed) : o(observed) { o->open = true; }

    bool write(std::span<const std::uint8_t> bytes) override {
        if (o->fail) return false;
        o->writes.emplace_back(bytes.begin(), bytes.end());
        return true;
    }
    void close() override {
        o->open = false;
        ++o->closes;
    }
    bool is_open() const override { return o->open; }
};

}  // namespace

int run();

int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    // --- report bytes ---------------------------------------------------------
    {
        const auto move = make_move_report(5, -6, 0, 0);
        CHECK_EQ(static_cast<int>(move.size()), 65);
        CHECK_EQ(move[0], kRawHidReportId);          // report id prefix
        CHECK_EQ(move[1], kRawHidCmdMove);
        CHECK_EQ(move[2], 5);
        CHECK_EQ(move[3], static_cast<std::uint8_t>(-6));
        CHECK_EQ(move[4], 0);
        CHECK_EQ(move[5], 0);
        // the payload is 64 bytes after the id: 59 trailing zeros
        CHECK_EQ(static_cast<int>(move.size()) - 6, 59);
        for (std::size_t i = 6; i < move.size(); ++i) CHECK_EQ(move[i], 0);

        // clamping, both directions
        const auto big = make_move_report(400, -400, 400, 0xFF);
        CHECK_EQ(big[2], 127);
        CHECK_EQ(big[3], static_cast<std::uint8_t>(-127));
        CHECK_EQ(big[4], 127);
        CHECK_EQ(big[5], 0xFF);
    }

    // --- move then click send the expected frames ------------------------------
    {
        Observed obs;
        double now = 100.0;
        RawHidBackend backend(RawHidBackend::Options{
            .find = [&obs] { ++obs.opens; return std::make_unique<FakeHid>(&obs); },
            .log = [](const std::string&) {},
            .now = [&now] { return now; },
        });

        backend.move(10, 2);
        CHECK_EQ(obs.writes.size(), 1u);
        CHECK_EQ(obs.writes[0][2], 10);
        CHECK_EQ(obs.writes[0][3], 2);

        backend.click("left");                        // down then up, no delay
        CHECK_EQ(obs.writes.size(), 3u);
        CHECK_EQ(obs.writes[1][5], 0x01);
        CHECK_EQ(obs.writes[2][5], 0x00);
        CHECK_EQ(backend.sends(), 3u);

        backend.reset();
        CHECK(!backend.is_available());
        CHECK_EQ(obs.closes, 1);
    }

    // --- a missing device is retried at most once a second ---------------------
    {
        Observed obs;
        double now = 0.0;
        int find_calls = 0;
        RawHidBackend backend(RawHidBackend::Options{
            .find = [&]() -> std::unique_ptr<HidDevice> {
                ++find_calls;
                return nullptr;
            },
            .log = [](const std::string&) {},
            .now = [&now] { return now; },
        });

        backend.move(1, 1);                 // first attempt
        CHECK_EQ(find_calls, 1);
        backend.move(1, 1);                 // throttled
        backend.move(1, 1);
        CHECK_EQ(find_calls, 1);
        now += 0.5;
        backend.move(1, 1);
        CHECK_EQ(find_calls, 1);
        now += 0.6;                         // past the 1 s window
        backend.move(1, 1);
        CHECK_EQ(find_calls, 2);
        CHECK(!backend.is_available());
    }

    // --- a failed write drops the handle and throttles the reopen --------------
    {
        Observed obs;
        double now = 0.0;
        int find_calls = 0;
        RawHidBackend backend(RawHidBackend::Options{
            .find = [&]() -> std::unique_ptr<HidDevice> {
                ++find_calls;
                return std::make_unique<FakeHid>(&obs);
            },
            .log = [](const std::string&) {},
            .now = [&now] { return now; },
        });

        backend.move(1, 1);
        CHECK(backend.is_available());
        obs.fail = true;
        backend.move(1, 1);
        CHECK_EQ(backend.failures(), 1u);
        CHECK(!backend.is_available());
        obs.fail = false;
        now += 0.4;
        backend.move(1, 1);                 // still throttled
        CHECK_EQ(find_calls, 1);
        now += 0.7;
        backend.move(1, 1);
        CHECK_EQ(find_calls, 2);
        CHECK(backend.is_available());
    }

    // --- factory --------------------------------------------------------------
    {
        clarity::core::Config cfg;
        cfg.makcu_port = "COM9";
        cfg.arduino_port = "COM8";

        CHECK(dynamic_cast<RawHidBackend*>(create_input_backend("rp2040", cfg).get()) != nullptr);
        CHECK(dynamic_cast<RawHidBackend*>(create_input_backend("rp2350", cfg).get()) != nullptr);
        CHECK(dynamic_cast<RawHidBackend*>(create_input_backend("rp2040_2350", cfg).get()) !=
              nullptr);
        CHECK(dynamic_cast<SendInputBackend*>(create_input_backend("sendinput", cfg).get()) !=
              nullptr);
        // unknown -> SendInput, like the oracle's BACKENDS miss
        CHECK(dynamic_cast<SendInputBackend*>(create_input_backend("nope", cfg).get()) !=
              nullptr);
    }

    return clarity::check::finish("rawhid_parity");
}
