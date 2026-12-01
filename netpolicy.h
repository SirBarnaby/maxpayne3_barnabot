// Max Payne 3 KEX: which addresses and names count as "this computer or the local network" (offline.h's guard).
// Plain functions without Windows types, so the rules can be tested on the build machine (test/netpolicy_test.cpp).
#pragma once
#include <cstdint>
#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <strings.h>
#define _stricmp strcasecmp
#endif

namespace kex {

// An IPv4 address in host order: unset, loopback, the three private ranges, link-local, multicast and broadcast.
inline bool LocalV4(uint32_t ip) {
    const uint32_t a = ip >> 24, b = (ip >> 16) & 0xFF;
    return ip == 0 || a == 127 || a == 10 || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168) || (a == 169 && b == 254) ||
           a >= 224;  // multicast, and the reserved range up to the broadcast address
}

// An IPv6 address: unset, loopback, IPv4 inside IPv6 by the IPv4 rule, link-local, unique local, multicast.
inline bool LocalV6(const unsigned char* b) {
    static const unsigned char kZero[16] = {};
    static const unsigned char kMapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};
    if (memcmp(b, kMapped, 12) == 0) return LocalV4((uint32_t)b[12] << 24 | (uint32_t)b[13] << 16 | (uint32_t)b[14] << 8 | b[15]);
    if (memcmp(b, kZero, 15) == 0 && (b[15] == 0 || b[15] == 1)) return true;
    return (b[0] == 0xFE && (b[1] & 0xC0) == 0x80) || (b[0] & 0xFE) == 0xFC || b[0] == 0xFF;
}

// A name that can only mean this computer or the local network: none, "localhost", a local address written out,
// this computer's own names, one word without a dot (a computer on the local network), or a ".local" name.
inline bool LocalName(const char* name, const char* own1, const char* own2) {
    if (!name || !*name || _stricmp(name, "localhost") == 0) return true;
    in_addr v4;
    in6_addr v6;
    if (inet_pton(AF_INET, name, &v4) == 1) return LocalV4(ntohl(v4.s_addr));
    if (inet_pton(AF_INET6, name, &v6) == 1) return LocalV6((const unsigned char*)&v6);
    if ((own1 && *own1 && _stricmp(name, own1) == 0) || (own2 && *own2 && _stricmp(name, own2) == 0)) return true;
    if (!strchr(name, '.')) return true;
    const size_t length = strlen(name);
    return length > 6 && _stricmp(name + length - 6, ".local") == 0;
}

}  // namespace kex
