// Runs on the build machine: checks the pattern search itself, and (when given the game exe) that every pattern the
// plugin relies on matches exactly once in the code the game ships unencrypted.
#include <cstdio>
#include <cstring>
#include <vector>

#include "../pattern.h"

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); ++g_failed; } } while (0)

struct Section { char name[9]; uint32_t va, vsize, raw, rawSize; };

int main(int argc, char** argv) {
    const uint8_t data[] = {0x10, 0xB9, 0x01, 0x02, 0x03, 0x04, 0xE8, 0xB9, 0x09, 0x09, 0x09, 0x09, 0xE9, 0xB9};
    auto r = kex::FindPattern(data, data + sizeof data, "B9 ? ? ? ? E8");
    CHECK(r.count == 1 && r.first == data + 1);
    r = kex::FindPattern(data, data + sizeof data, "B9 ? ? ? ?");
    CHECK(r.count == 2 && r.first == data + 1);
    r = kex::FindPattern(data, data + sizeof data, "b9");
    CHECK(r.count == 3);
    r = kex::FindPattern(data, data + sizeof data, "E9 B9");
    CHECK(r.count == 1 && r.first == data + 12);
    r = kex::FindPattern(data, data + sizeof data, "E9 B9 00");
    CHECK(r.count == 0 && r.first == nullptr);
    r = kex::FindPattern(data, data + 2, "10 B9 01");
    CHECK(r.count == 0);
    r = kex::FindPattern(data, data + sizeof data, "? B9");
    CHECK(r.count == 0);  // a pattern may not start with a wildcard

    if (argc > 1) {
        FILE* f = fopen(argv[1], "rb");
        if (!f) { printf("cannot open %s\n", argv[1]); return 2; }
        std::vector<uint8_t> exe;
        uint8_t buf[1 << 16];
        for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) exe.insert(exe.end(), buf, buf + n);
        fclose(f);
        uint32_t pe; memcpy(&pe, &exe[0x3c], 4);
        uint16_t nsec, optSize; memcpy(&nsec, &exe[pe + 6], 2); memcpy(&optSize, &exe[pe + 20], 2);
        uint32_t base; memcpy(&base, &exe[pe + 24 + 28], 4);
        Section text = {};
        for (int i = 0; i < nsec; ++i) {
            const uint8_t* s = &exe[pe + 24 + optSize + 40 * i];
            if (memcmp(s, ".text", 6) != 0) continue;
            memcpy(text.name, s, 8);
            memcpy(&text.vsize, s + 8, 4); memcpy(&text.va, s + 12, 4);
            memcpy(&text.rawSize, s + 16, 4); memcpy(&text.raw, s + 20, 4);
        }
        CHECK(text.rawSize > 0);
        const uint8_t* begin = &exe[text.raw];
        const uint8_t* end = begin + text.rawSize;
        struct { const char* what; const char* pattern; } wanted[] = {
            {"native lookup function", "53 8B 59 04 85 DB"},
            {"native table pointer", "B9 ? ? ? ? E8 ? ? ? ? 85 C0 75 07"},
        };
        for (auto& w : wanted) {
            r = kex::FindPattern(begin, end, w.pattern);
            uint32_t va = r.first ? base + text.va + (uint32_t)(r.first - begin) : 0;
            printf("%-24s matches %d, first at %#x\n", w.what, r.count, va);
            CHECK(r.count == 1);
            CHECK(r.first && (size_t)(r.first - begin) >= 0x100000);  // outside the protected start of the code
        }

        // The LAN flag: the compare must be followed by the load of the "MO_LAN" label (session.cpp checks the same).
        r = kex::FindPattern(begin, end, "80 3D ? ? ? ? 00 74 07 B8 ? ? ? ? EB 1E");
        CHECK(r.count == 1);
        if (r.count == 1) {
            CHECK((size_t)(r.first - begin) >= 0x100000);
            uint32_t flagVa, labelVa;
            memcpy(&flagVa, r.first + 2, 4);
            memcpy(&labelVa, r.first + 10, 4);
            const char* label = "";
            for (int i = 0; i < nsec; ++i) {
                const uint8_t* s = &exe[pe + 24 + optSize + 40 * i];
                uint32_t va, rawSize, raw;
                memcpy(&va, s + 12, 4); memcpy(&rawSize, s + 16, 4); memcpy(&raw, s + 20, 4);
                if (labelVa >= base + va && labelVa < base + va + rawSize) label = (const char*)&exe[raw + (labelVa - base - va)];
            }
            printf("%-24s matches 1, flag at %#x, label \"%.8s\"\n", "LAN flag", flagVa, label);
            CHECK(strcmp(label, "MO_LAN") == 0);
        }

        // The lobby pointer: the match-started check calls an accessor that is "load the pointer, return" (lobby.cpp).
        r = kex::FindPattern(begin, end, "E8 ? ? ? ? 33 C9 83 78 18 09 0F 94 C1 8A C1 C3");
        CHECK(r.count == 1);
        if (r.count == 1) {
            CHECK((size_t)(r.first - begin) >= 0x100000);
            int32_t distance;
            memcpy(&distance, r.first + 1, 4);
            const uint8_t* accessor = r.first + 5 + distance;
            CHECK(accessor >= begin + 0x100000 && accessor + 6 <= end);
            CHECK(accessor[0] == 0xA1 && accessor[5] == 0xC3);
            uint32_t pointerVa;
            memcpy(&pointerVa, accessor + 1, 4);
            printf("%-24s matches 1, pointer kept at %#x\n", "lobby pointer", pointerVa);
        }
    }
    printf(g_failed ? "%d check(s) FAILED\n" : "all checks passed\n", g_failed);
    return g_failed ? 1 : 0;
}
