#pragma once
// Port of SerialBackend + its three dialects (oracle main.py:456-523).
//
// All three MCU backends share the port, the readiness gate and the error handling; only
// the wire format differs. Notable, all deliberate:
//   * there is NO zero-delta guard here (unlike SendInput) - move(0,0) still writes
//   * every write is wrapped: a failure logs and returns, it never propagates
//   * clicks are a no-op for Arduino and RP2040/2350; only Makcu sends one, and it ignores
//     the button name
//   * a port that fails to open leaves the backend unavailable so the runtime falls back
//
// The port sits behind a seam so tests record bytes without hardware.

#include "payload/input/backend.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>

namespace clarity::payload::input {

class SerialPort {
public:
    virtual ~SerialPort() = default;
    virtual bool write(std::span<const std::uint8_t> bytes) = 0;
    virtual void close() = 0;
    virtual bool is_open() const = 0;
};

// Opens a real COM port (CreateFile \\.\COMx, 115200 8N1, 1 ms timeouts, input flush).
std::unique_ptr<SerialPort> open_win32_serial(const std::string& port, int baudrate);

class SerialBackend : public InputBackend {
public:
    using PortFactory = std::function<std::unique_ptr<SerialPort>(const std::string&, int)>;
    using LogFn = std::function<void(const std::string&)>;

    SerialBackend(std::string port, int baudrate = 115200, PortFactory factory = {},
                  LogFn log = {});

    void move(int dx, int dy) override;          // NotImplementedError in the ABC
    void click(std::string_view button) override;  // base: no-op
    void reset() override;
    bool is_available() override;

protected:
    // subclass tag for the log prefix ("Makcu", "Arduino", "RP2040")
    void set_tag(std::string tag) { tag_ = std::move(tag); }

    // writes if available; logs "<tag> <what> error: ..." on failure. Returns whether a
    // write was attempted successfully.
    bool send(std::span<const std::uint8_t> bytes, const char* what);

    std::unique_ptr<SerialPort> port_;           // oracle self._ser

private:
    void connect();                              // oracle _connect

    std::string port_name_;
    int baudrate_;
    PortFactory factory_;
    LogFn log_;
    std::string tag_ = "Serial";
};

// "rp2350", "rp2040_2350" and "rp2040-2350" all resolve to the one backend id, so
// users can spell the chip however they like without a config migration.
std::string_view canonical_backend_name(std::string_view name);

class MakcuBackend final : public SerialBackend {
public:
    explicit MakcuBackend(std::string port, PortFactory factory = {}, LogFn log = {});
    void move(int dx, int dy) override;
    void click(std::string_view button) override;
};

class ArduinoBackend final : public SerialBackend {
public:
    explicit ArduinoBackend(std::string port, PortFactory factory = {}, LogFn log = {});
    void move(int dx, int dy) override;
};

// The same wire format serves RP2040 and RP2350; the id stays "rp2040" and
// canonical_backend_name() folds the 2350 spellings onto it.
class RP2040Backend final : public SerialBackend {
public:
    explicit RP2040Backend(std::string port, PortFactory factory = {}, LogFn log = {});
    void move(int dx, int dy) override;
};

}  // namespace clarity::payload::input
