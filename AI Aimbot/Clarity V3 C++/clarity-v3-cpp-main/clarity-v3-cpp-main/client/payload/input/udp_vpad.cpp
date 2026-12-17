#include "payload/input/udp_vpad.h"

#include "core/config.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <utility>


namespace clarity::payload::input {
namespace {

void default_log(const std::string& line) { std::printf("%s\n", line.c_str()); }

// Python's f"{v:.4f}": round-half-even, always 4 decimals, keeps the sign of -0.0
std::string format4(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.4f", v);
    return buf;
}

class Win32UdpSocket final : public UdpSocket {
public:
    Win32UdpSocket() {
        WSADATA wsa{};
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            throw std::runtime_error("WSAStartup failed");
        }
        sock_ = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (sock_ == INVALID_SOCKET) {
            const int err = WSAGetLastError();
            WSACleanup();
            throw std::runtime_error("socket() failed (err " + std::to_string(err) + ")");
        }
    }

    ~Win32UdpSocket() override { close(); }

    bool send_to(std::span<const std::uint8_t> bytes, const std::string& ip,
                 std::uint16_t port) override {
        if (sock_ == INVALID_SOCKET) return false;

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        if (::inet_pton(AF_INET, ip.c_str(), &addr.sin_addr) != 1) return false;

        const int sent = ::sendto(sock_, reinterpret_cast<const char*>(bytes.data()),
                                  static_cast<int>(bytes.size()), 0,
                                  reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
        return sent == static_cast<int>(bytes.size());
    }

    void close() override {
        if (sock_ != INVALID_SOCKET) {
            ::closesocket(sock_);
            sock_ = INVALID_SOCKET;
            WSACleanup();
        }
    }

private:
    SOCKET sock_ = INVALID_SOCKET;
};

}  // namespace

std::unique_ptr<UdpSocket> open_udp_socket() { return std::make_unique<Win32UdpSocket>(); }

// oracle __init__ (:405-412)
UdpVpadBackend::UdpVpadBackend(std::string ip, int port, SocketFactory factory, LogFn log)
    : ip_(std::move(ip)),
      port_(static_cast<std::uint16_t>(port)),
      factory_(factory ? std::move(factory) : &open_udp_socket),
      log_(log ? std::move(log) : &default_log) {
    connect();
}

// oracle _connect (:414-418)
void UdpVpadBackend::connect() {
    try {
        sock_ = factory_();
    } catch (const std::exception& e) {
        log_("[DS4Rewasd] Failed to create socket: " + std::string(e.what()));
        sock_.reset();
    }
}

// oracle move (:419-438)
void UdpVpadBackend::move(int dx, int dy) {
    if (!sock_) return;

    // live sensitivity, clamped at 0.05 exactly as the oracle does
    double sens = 1.0;
    if (cfg_ != nullptr) {
        try {
            sens = cfg_->get().ds4_sensitivity;
        } catch (...) {
            sens = 1.0;
        }
    }
    const double max_delta = 100.0 / std::max(0.05, sens);
    const double sx = std::max(-1.0, std::min(1.0, static_cast<double>(dx) / max_delta));
    const double sy = std::max(-1.0, std::min(1.0, static_cast<double>(dy) / max_delta));

    std::string msg = format4(sx) + "," + format4(sy) + ",0.0";

    try {
        const bool ok = sock_->send_to(
            std::span<const std::uint8_t>(
                reinterpret_cast<const std::uint8_t*>(msg.data()), msg.size()),
            ip_, port_);
        if (!ok) log_("[DS4Rewasd] Send error: sendto failed");
    } catch (const std::exception& e) {
        log_("[DS4Rewasd] Send error: " + std::string(e.what()));
    }
}

// oracle click (:440-441)
void UdpVpadBackend::click(std::string_view) {}

// oracle reset (:443-450): zero packet, then close and forget the socket
void UdpVpadBackend::reset() {
    if (!sock_) return;
    static const char zero[] = "0.0000,0.0000,0.0000";
    try {
        (void)sock_->send_to(
            std::span<const std::uint8_t>(
                reinterpret_cast<const std::uint8_t*>(zero), sizeof(zero) - 1),
            ip_, port_);
    } catch (...) {
        // oracle swallows this one
    }
    sock_->close();
    sock_.reset();
}

// oracle is_available (:452-453)
bool UdpVpadBackend::is_available() { return sock_ != nullptr; }

}  // namespace clarity::payload::input
