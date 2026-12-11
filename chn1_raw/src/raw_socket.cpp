#include "raw_socket.hpp"
#include "log.hpp"

#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <net/if.h>
#include <net/if_arp.h>
#include <netpacket/packet.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <system_error>
#include <unistd.h>

namespace comm_poc {
namespace {
[[noreturn]] void fail(const char* operation) {
    throw std::system_error(errno, std::generic_category(), operation);
}
}

RawSocket::~RawSocket() {
    if (socket_ >= 0) ::close(socket_);
}

void RawSocket::open() {
    peers_ = read_peers(cfg_.peer_dir);
    ifindex_ = if_nametoindex(cfg_.iface.c_str());
    if (!ifindex_) fail("if_nametoindex");
    // Protocol zero keeps reception disabled until bind selects the lab port.
    socket_ = ::socket(AF_PACKET, SOCK_RAW | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (socket_ < 0) fail("socket(AF_PACKET, SOCK_RAW)");

    ifreq req{};
    if (cfg_.iface.size() >= sizeof(req.ifr_name)) throw std::invalid_argument("interface name too long");
    std::memcpy(req.ifr_name, cfg_.iface.c_str(), cfg_.iface.size() + 1);
    if (::ioctl(socket_, SIOCGIFHWADDR, &req) < 0) fail("SIOCGIFHWADDR");
    const auto& local = peers_[cfg_.chain_role];
    if (req.ifr_hwaddr.sa_family != ARPHRD_ETHER ||
        std::memcmp(req.ifr_hwaddr.sa_data, local.data(), local.size()) != 0) {
        throw std::runtime_error("expected registered Ethernet MAC on " + cfg_.iface);
    }

    sockaddr_ll addr{};
    addr.sll_family = AF_PACKET;
    addr.sll_protocol = htons(kChnEtherType);
    addr.sll_ifindex = ifindex_;
    if (::bind(socket_, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) < 0) fail("bind(AF_PACKET)");
    log_info("AF_PACKET socket ready: iface=" + cfg_.iface + " type=SOCK_RAW EtherType=0x88B5");
}

bool RawSocket::poll(int timeout_ms) {
    if (timeout_ms == 0) return true; // receive() already performs a nonblocking check.
    pollfd pfd{socket_, POLLIN, 0};
    const int rc = ::poll(&pfd, 1, timeout_ms);
    if (rc < 0 && errno == EINTR) return false;
    if (rc < 0) fail("poll(AF_PACKET)");
    if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) throw std::runtime_error("AF_PACKET poll error");
    return (pfd.revents & POLLIN) != 0;
}

int RawSocket::receive(RxDatagram* out, int max_count) {
    uint8_t frame[kMaxPacketBytes];
    int accepted = 0;
    for (int i = 0; i < max_count; ++i) {
        const auto n = ::recv(socket_, frame, sizeof(frame), MSG_TRUNC);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) break;
        if (n < 0) fail("recv(AF_PACKET)");
        if (static_cast<size_t>(n) <= sizeof(frame) &&
            read_frame(frame, n, peers_, cfg_.chain_role, out[accepted])) ++accepted;
    }
    return accepted;
}

void RawSocket::send_batch(const uint8_t* const* data, const std::size_t* lengths, int count) {
    uint8_t frame[kMaxPacketBytes];
    sockaddr_ll addr{};
    addr.sll_family = AF_PACKET;
    addr.sll_protocol = htons(kChnEtherType);
    addr.sll_ifindex = ifindex_;
    addr.sll_halen = peers_[cfg_.chain_role].size();
    for (int i = 0; i < count; ++i) {
        if (lengths[i] < kChainHeaderSize) throw std::invalid_argument("short CHN1 message");
        const auto type = static_cast<ChainType>(data[i][offsetof(ChainHeader, type)]);
        for (int role = 1; role <= 3; ++role) {
            if (!delivers(type, cfg_.chain_role, role)) continue;
            const auto& dest = peers_[role];
            std::copy(dest.begin(), dest.end(), addr.sll_addr);
            const auto len = write_frame(frame, sizeof(frame), peers_[cfg_.chain_role], dest, data[i], lengths[i]);
            ssize_t n;
            do {
                n = ::sendto(socket_, frame, len, 0, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
            } while (n < 0 && errno == EINTR);
            if (n < 0) fail("sendto(AF_PACKET)");
            if (static_cast<size_t>(n) != len) throw std::runtime_error("short AF_PACKET send");
        }
    }
}

} // namespace comm_poc
