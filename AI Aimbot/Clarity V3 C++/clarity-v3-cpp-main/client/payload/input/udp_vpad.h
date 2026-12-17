#pragma once
// Port of DS4RewasdBackend (oracle main.py:404-453).
//
// Sends "sx,sy,0.0" ASCII datagrams to a virtual-pad listener. Deliberate parity points:
//   * no zero-delta guard - move(0,0) still sends (like the serial backends)
//   * sensitivity is read from the live config every call, clamped to >= 0.05; the
//     resulting delta is clamped to [-1, 1] and printed with 4 decimals
//   * reset() sends an explicit zero packet, then closes and forgets the socket, so the
//     backend is unavailable afterwards
//   * click() is a no-op - the listener maps buttons from the pad itself
//   * a socket that cannot be created leaves the backend unavailable
//
// The socket sits behind a seam so tests record datagrams without a listener.

#include "payload/input/backend.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>

namespace clarity::core {
class ConfigManager;
}

namespace clarity::payload::input {

class UdpSocket {
public:
    virtual ~UdpSocket() = default;
    virtual bool send_to(std::span<const std::uint8_t> bytes, const std::string& ip,
                         std::uint16_t port) = 0;
    virtual void close() = 0;
};

std::unique_ptr<UdpSocket> open_udp_socket();

class UdpVpadBackend final : public InputBackend {
public:
    using SocketFactory = std::function<std::unique_ptr<UdpSocket>()>;
    using LogFn = std::function<void(const std::string&)>;

    explicit UdpVpadBackend(std::string ip = "127.0.0.1", int port = 12345,
                            SocketFactory factory = {}, LogFn log = {});

    void move(int dx, int dy) override;
    void click(std::string_view button) override;   // no-op
    void reset() override;
    bool is_available() override;

    // the runtime attaches its config so sensitivity stays live (:410, :2291-2292)
    void set_config(clarity::core::ConfigManager* cfg) { cfg_ = cfg; }

private:
    void connect();

    std::string ip_;
    std::uint16_t port_;
    SocketFactory factory_;
    LogFn log_;
    std::unique_ptr<UdpSocket> sock_;              // oracle self._sock
    clarity::core::ConfigManager* cfg_ = nullptr;  // oracle self._cfg
};

}  // namespace clarity::payload::input
