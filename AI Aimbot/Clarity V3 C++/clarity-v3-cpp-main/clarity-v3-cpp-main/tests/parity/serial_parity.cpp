// Parity test: the three serial wire dialects.
//
// Hardware-free - a fake port records the exact bytes. Pins the odd parts on purpose:
// there is no zero-delta guard here, only Makcu clicks (and it ignores the button),
// every write failure is swallowed into a log line, and a port that will not open
// leaves the backend unavailable rather than throwing.
//
// Observation state lives outside the port: reset() destroys the port, so a pointer to
// it dangles (learned the hard way here).

#include "check.h"
#include "core/crypto.h"
#include "parity/fixture_io.h"
#include "payload/input/serial.h"

#include <nlohmann/json.hpp>

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using nlohmann::json;
using clarity::fixture::load_text;
using clarity::payload::input::ArduinoBackend;
using clarity::payload::input::MakcuBackend;
using clarity::payload::input::RP2040Backend;
using clarity::payload::input::SerialBackend;
using clarity::payload::input::SerialPort;
using clarity::payload::input::canonical_backend_name;

// survives the port's destruction
struct Observed {
    std::vector<std::string> writes;
    bool open = true;
    bool closed = false;
    bool fail = false;
    std::string opened_port;
    int opened_baud = 0;
};

struct FakePort final : SerialPort {
    Observed* o;
    explicit FakePort(Observed* observed) : o(observed) {}

    bool write(std::span<const std::uint8_t> bytes) override {
        if (o->fail) throw std::runtime_error("write timeout");
        o->writes.push_back(clarity::core::crypto::to_hex(bytes));
        return true;
    }
    void close() override {
        o->open = false;
        o->closed = true;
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
    const auto f = json::parse(load_text("serial"));

    for (const auto& c : f.at("cases")) {
        const std::string name = c.at("backend").get<std::string>();

        Observed obs;
        std::vector<std::string> logs;

        // std::function needs a copyable target, so the factory builds the port itself
        auto factory = [&obs](const std::string& p, int baud) -> std::unique_ptr<SerialPort> {
            obs.opened_port = p;
            obs.opened_baud = baud;
            return std::make_unique<FakePort>(&obs);
        };
        auto logger = [&logs](const std::string& s) { logs.push_back(s); };

        std::unique_ptr<SerialBackend> backend;
        if (name == "makcu") {
            backend = std::make_unique<MakcuBackend>("COM7", factory, logger);
        } else if (name == "arduino") {
            backend = std::make_unique<ArduinoBackend>("COM7", factory, logger);
        } else {
            backend = std::make_unique<RP2040Backend>("COM7", factory, logger);
        }

        CHECK_EQ(obs.opened_port, std::string("COM7"));
        CHECK_EQ(obs.opened_baud, f.at("baudrate").get<int>());

        for (const auto& step : c.at("steps")) {
            const std::string kind = step.at(0).get<std::string>();
            if (kind == "move") {
                backend->move(step.at(1).get<int>(), step.at(2).get<int>());
            } else {
                backend->click(step.at(1).get<std::string>());
            }
        }

        const auto& want = c.at("writes_hex");
        CHECK_MSG(obs.writes.size() == want.size(),
                  name + ": " + std::to_string(obs.writes.size()) + " writes, want " +
                      std::to_string(want.size()));
        for (std::size_t i = 0; i < obs.writes.size() && i < want.size(); ++i) {
            CHECK_MSG(obs.writes[i] == want[i].get<std::string>(),
                      name + " write " + std::to_string(i) + ": got " + obs.writes[i] +
                          " want " + want[i].get<std::string>());
        }

        CHECK_EQ(backend->is_available(), c.at("available_before_reset").get<bool>());
        backend->reset();
        CHECK_EQ(backend->is_available(), c.at("available_after_reset").get<bool>());
        CHECK_EQ(obs.closed, c.at("closed").get<bool>());

        // after reset a move is silent: no new write, no log
        const std::size_t before = obs.writes.size();
        backend->move(5, 5);
        CHECK_EQ(obs.writes.size(), before);
        CHECK(logs.empty());
    }

    // --- backend id aliases: the 2350 spellings fold onto the one id --------------
    {
        CHECK_EQ(canonical_backend_name("rp2040"), std::string_view("rp2040"));
        CHECK_EQ(canonical_backend_name("rp2350"), std::string_view("rp2040"));
        CHECK_EQ(canonical_backend_name("rp2040_2350"), std::string_view("rp2040"));
        CHECK_EQ(canonical_backend_name("rp2040-2350"), std::string_view("rp2040"));
        CHECK_EQ(canonical_backend_name("makcu"), std::string_view("makcu"));
        CHECK_EQ(canonical_backend_name("nonsense"), std::string_view("nonsense"));
    }

    // --- connect failure --------------------------------------------------------
    {
        std::vector<std::string> logs;
        auto factory = [](const std::string&, int) -> std::unique_ptr<SerialPort> {
            throw std::runtime_error("access denied");
        };
        MakcuBackend backend("COM99", factory, [&](const std::string& s) { logs.push_back(s); });

        const auto& want_logs = f.at("connect_failure").at("logs");
        CHECK_EQ(logs.size(), want_logs.size());
        if (!logs.empty() && !want_logs.empty()) {
            CHECK_EQ(logs[0], want_logs[0].get<std::string>());
        }
        CHECK_EQ(backend.is_available(), f.at("connect_failure").at("available").get<bool>());
        backend.move(1, 2);                       // silent, no port
        backend.reset();
    }

    // --- write failure ----------------------------------------------------------
    {
        std::vector<std::string> logs;
        Observed obs;
        obs.fail = true;
        auto factory = [&obs](const std::string&, int) -> std::unique_ptr<SerialPort> {
            return std::make_unique<FakePort>(&obs);
        };
        ArduinoBackend backend("COM8", factory, [&](const std::string& s) { logs.push_back(s); });
        backend.move(3, 4);
        backend.click("left");                    // arduino click is a no-op

        const auto& want_logs = f.at("write_failure").at("logs");
        CHECK_EQ(logs.size(), want_logs.size());
        if (!logs.empty() && !want_logs.empty()) {
            CHECK_EQ(logs[0], want_logs[0].get<std::string>());
        }
        CHECK(backend.is_available());            // a failed write does not close the port
    }

    return clarity::check::finish("serial_parity");
}
