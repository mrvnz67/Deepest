#include "socks5_udp.hpp"

#include <cstring>
#include <map>
#include <mutex>

namespace {

struct RelayEntry {
    sockaddr_storage addr{};
    int len = 0;
};

std::mutex& registry_mutex() {
    static std::mutex m;
    return m;
}

std::map<std::intptr_t, RelayEntry>& registry() {
    static std::map<std::intptr_t, RelayEntry> r;
    return r;
}

}  // namespace

namespace nxrth::net {

void socks5_relay_register(std::intptr_t socket_handle, const sockaddr* relay_addr,
                           socklen_t relay_len) {
    if (!relay_addr || relay_len <= 0 ||
        relay_len > static_cast<socklen_t>(sizeof(sockaddr_storage))) {
        return;
    }
    RelayEntry e;
    std::memcpy(&e.addr, relay_addr, static_cast<std::size_t>(relay_len));
    e.len = static_cast<int>(relay_len);
    std::lock_guard<std::mutex> lk(registry_mutex());
    registry()[socket_handle] = e;
}

void socks5_relay_unregister(std::intptr_t socket_handle) {
    std::lock_guard<std::mutex> lk(registry_mutex());
    registry().erase(socket_handle);
}

}  // namespace nxrth::net

extern "C" int nxrth_socks5_relay_for(intptr_t socket_handle, struct sockaddr_storage* out_addr,
                                      int* out_len) {
    std::lock_guard<std::mutex> lk(registry_mutex());
    auto it = registry().find(static_cast<std::intptr_t>(socket_handle));
    if (it == registry().end()) return 0;
    if (out_addr) std::memcpy(out_addr, &it->second.addr, sizeof(sockaddr_storage));
    if (out_len) *out_len = it->second.len;
    return 1;
}

extern "C" int nxrth_socks5_build_header(const struct sockaddr* target, unsigned char* out,
                                         int cap) {
    if (!target || !out || cap <= 0) return -1;
    std::vector<std::uint8_t> hdr = nxrth::net::Socks5UdpSocket::create_udp_header(target);
    if (static_cast<int>(hdr.size()) > cap) return -1;
    std::memcpy(out, hdr.data(), hdr.size());
    return static_cast<int>(hdr.size());
}

extern "C" int nxrth_socks5_parse_header(const unsigned char* data, int len,
                                         struct sockaddr_storage* src, int* src_len,
                                         int* payload_off) {
    if (!data || len < 0) return -1;
    sockaddr_storage local_src{};
    socklen_t local_src_len = 0;
    const std::uint8_t* payload = nullptr;
    std::size_t payload_len = 0;
    bool ok = nxrth::net::Socks5UdpSocket::parse_udp_header(
        reinterpret_cast<const std::uint8_t*>(data), static_cast<std::size_t>(len), local_src,
        local_src_len, &payload, &payload_len, nullptr);
    if (!ok || payload == nullptr) return -1;
    if (src) std::memcpy(src, &local_src, sizeof(sockaddr_storage));
    if (src_len) *src_len = static_cast<int>(local_src_len);
    if (payload_off) {
        *payload_off = static_cast<int>(payload - reinterpret_cast<const std::uint8_t*>(data));
    }
    return static_cast<int>(payload_len);
}
