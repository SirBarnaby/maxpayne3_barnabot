// Checks the guard's rules (netpolicy.h). Linux: g++ -std=c++20 -I.. -o /tmp/np netpolicy_test.cpp && /tmp/np
#include "netpolicy.h"

#include <cstdio>

int failed = 0;
void Check(bool ok, const char* what) {
    if (!ok) ++failed, printf("FAILED: %s\n", what);
}

int main() {
    using kex::LocalName;
    using kex::LocalV4;
    Check(LocalV4(0x7F000001), "127.0.0.1");
    Check(LocalV4(0xAC140A02), "172.20.10.2 (phone hotspot)");
    Check(LocalV4(0xC0A80105), "192.168.1.5");
    Check(LocalV4(0x0A000001), "10.0.0.1");
    Check(LocalV4(0xFFFFFFFF), "broadcast");
    Check(LocalV4(0xE00000FB), "multicast 224.0.0.251");
    Check(LocalV4(0xA9FE0101), "169.254.1.1");
    Check(!LocalV4(0xC0A90101), "192.169.1.1 is the internet");
    Check(!LocalV4(0xAC200001), "172.32.0.1 is the internet");
    Check(!LocalV4(0x68D4C8C8), "104.212.200.200 is the internet");
    Check(!LocalV4(0x08080808), "8.8.8.8 is the internet");
    Check(LocalName(nullptr, "", ""), "no name");
    Check(LocalName("localhost", "", ""), "localhost");
    Check(LocalName("LOCALHOST", "", ""), "LOCALHOST");
    Check(LocalName("192.168.0.10", "", ""), "local address text");
    Check(!LocalName("8.8.4.4", "", ""), "internet address text");
    Check(LocalName("::1", "", ""), "::1");
    Check(LocalName("fe80::1", "", ""), "fe80::1");
    Check(!LocalName("2001:4860::8888", "", ""), "internet IPv6");
    Check(LocalName("::ffff:192.168.1.2", "", ""), "mapped local IPv4");
    Check(!LocalName("::ffff:8.8.8.8", "", ""), "mapped internet IPv4");
    Check(LocalName("DESKTOP-AO4OVQB", "desktop-ao4ovqb", ""), "own name");
    Check(LocalName("otherpc", "", ""), "one word");
    Check(LocalName("printer.local", "", ""), ".local");
    Check(!LocalName("prod.ros.rockstargames.com", "", ""), "Rockstar servers");
    Check(!LocalName("rockstargames.com", "", ""), "Rockstar site");
    Check(!LocalName("x.local.example.com", "", ""), "local inside an internet name");
    Check(!LocalName("socialclub.rockstargames.com", "pc", "PC"), "Social Club");
    printf("netpolicy_test: %s\n", failed ? "FAILED" : "all passed");
    return failed ? 1 : 0;
}
