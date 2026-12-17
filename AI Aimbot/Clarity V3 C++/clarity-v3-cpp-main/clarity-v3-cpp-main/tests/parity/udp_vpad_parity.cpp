// Parity test: virtual-pad datagrams.
//
// Pins the wire format ('<sx:.4f>,<sy:.4f>,0.0'), the [-1,1] clamp, the 0.05 sensitivity
// floor, the absence of a zero-delta guard, and the reset contract (explicit zero packet
// then close, backend unavailable afterwards).

#include "check.h"
#include "core/config.h"
#include "core/crypto.h"
#include "parity/fixture_io.h"
#include "payload/input/udp_vpad.h"

#include <nlohmann/json.hpp>

#include <memory>
#include <string>
#include <vector>

namespace {
using nlohmann::json;
using clarity::fixture::load_text;
using clarity::payload::input::UdpSocket;
using clarity::payload::input::UdpVpadBackend;

// survives the socket's destruction
struct Observed {
    std::vector<std::string> packets;
    std::vector<std::string> addrs;
    bool closed = false;
    bool fail_send = false;
};

struct FakeSocket final : UdpSocket {
    Observed* o;
    explicit FakeSocket(Observed* observed) : o(observed) {}

    bool send_to(std::span<const std::uint8_t> bytes, const std::string& ip,
                 std::uint16_t port) override {
        if (o->fail_send) return false;
        o->packets.push_back(clarity::core::crypto::to_hex(bytes));
        o->addrs.push_back(ip + ":" + std::to_string(port));
        return true;
    }
    void close() override { o->closed = true; }
};

}  // namespace

int run();

int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    const auto f = json::parse(load_text("udp_vpad"));
    const std::string want_ip = f.at("ip").get<std::string>();
    const int want_port = f.at("port").get<int>();

    for (const auto& c : f.at("cases")) {
        Observed obs;
        std::vector<std::string> logs;

        auto factory = [&obs]() -> std::unique_ptr<UdpSocket> {
            return std::make_unique<FakeSocket>(&obs);
        };
        UdpVpadBackend backend(want_ip, want_port, factory,
                               [&logs](const std::string& s) { logs.push_back(s); });

        // live sensitivity through the real config object, as the runtime attaches it
        clarity::core::ConfigManager cfg("no-such-config-vpad.json");
        cfg.get().ds4_sensitivity = c.at("sensitivity").get<double>();
        backend.set_config(&cfg);

        for (const auto& step : c.at("steps")) {
            backend.move(step.at(1).get<int>(), step.at(2).get<int>());
        }
        backend.click("left");            // no-op: must add no packet

        // the fixture's `sent` includes the reset packet appended last; compare moves now
        const auto& want = c.at("sent");
        const std::size_t move_packets = want.size() - 1;
        CHECK_MSG(obs.packets.size() == move_packets,
                  std::to_string(c.at("sensitivity").get<double>()) + ": " +
                      std::to_string(obs.packets.size()) + " packets, want " +
                      std::to_string(move_packets));
        for (std::size_t i = 0; i < obs.packets.size() && i < move_packets; ++i) {
            CHECK_MSG(obs.packets[i] == want[i].at("hex").get<std::string>(),
                      "packet " + std::to_string(i) + ": got " + obs.packets[i] + " want " +
                          want[i].at("hex").get<std::string>());
            CHECK_EQ(obs.addrs[i], want_ip + ":" + std::to_string(want_port));
        }
        CHECK(logs.empty());

        CHECK_EQ(backend.is_available(), c.at("available_before_reset").get<bool>());
        backend.reset();                  // zero packet + close
        CHECK_EQ(backend.is_available(), c.at("available_after_reset").get<bool>());
        CHECK_EQ(obs.closed, c.at("closed").get<bool>());

        // reset appends exactly one packet, and it is the fixture's zero vector
        CHECK_EQ(obs.packets.size(), want.size());
        if (obs.packets.size() == want.size()) {
            CHECK_EQ(obs.packets.back(), want.back().at("hex").get<std::string>());
        }

        // after reset: silent
        const std::size_t before = obs.packets.size();
        backend.move(9, 9);
        CHECK_EQ(obs.packets.size(), before);
    }

    // --- connect failure --------------------------------------------------------
    {
        std::vector<std::string> logs;
        auto factory = []() -> std::unique_ptr<UdpSocket> {
            throw std::runtime_error("no sockets");
        };
        UdpVpadBackend backend(want_ip, want_port, factory,
                               [&logs](const std::string& s) { logs.push_back(s); });

        const auto& want_logs = f.at("connect_failure").at("logs");
        CHECK_EQ(logs.size(), want_logs.size());
        if (!logs.empty() && !want_logs.empty()) {
            CHECK_EQ(logs[0], want_logs[0].get<std::string>());
        }
        CHECK_EQ(backend.is_available(), f.at("connect_failure").at("available").get<bool>());
        backend.move(1, 2);
        backend.reset();
    }

    // --- send failure is logged, socket stays open ------------------------------
    {
        Observed obs;
        obs.fail_send = true;
        std::vector<std::string> logs;
        auto factory = [&obs]() -> std::unique_ptr<UdpSocket> {
            return std::make_unique<FakeSocket>(&obs);
        };
        UdpVpadBackend backend(want_ip, want_port, factory,
                               [&logs](const std::string& s) { logs.push_back(s); });
        backend.move(4, 4);
        CHECK_EQ(logs.size(), 1u);
        if (!logs.empty()) CHECK_EQ(logs[0], std::string("[DS4Rewasd] Send error: sendto failed"));
        CHECK(backend.is_available());
    }

    return clarity::check::finish("udp_vpad_parity");
}
