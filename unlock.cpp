#include "unlock.h"

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

#include "command.h"
#include "gamecode.h"
#include "lab.h"
#include "log.h"
#include "paths.h"
#include "pattern.h"
#include "profileguard.h"

namespace kex {

namespace {

const char kWord[] = "PAINKILLERS";
const int kWordLength = sizeof kWord - 1;
const uint32_t kGetNumberOfPlayers = 0x4C1B8867;  // the script command: people in the session (bots are none)
const unsigned long kLookEveryMs = 1000;

// The game's "is this unlocked" asks its unlock list, which it reaches through one pointer. That code (researched
// build, place in the program file) names the pointer; it is read from there after the bytes around it are checked.
const uint32_t kAskCode = 0x4C4720;
const char kAskCodeBytes[] = "8B 44 24 04 56 8B 35 ?? ?? ?? ?? 6A 00 50 E8";
const int kAskCodeLength = 15, kAskCodePointer = 7;
// The list: a table of chains. A link is {name number, record, next link}; a record repeats the name number and
// has its "locked" bit in a flags byte.
const int kListChains = 0x24, kListChainCount = 0x28, kListRecordCount = 0x2A;
const int kLinkName = 0, kLinkRecord = 4, kLinkNext = 8, kLinkBytes = 12;
const int kRecordName = 4, kRecordFlags = 0x1C, kRecordBytes = 0x20;
const uint8_t kLocked = 1;
const int kMostChains = 8192, kMostRecords = 8192;

struct Opened {
    uint8_t* record;
    uint32_t name;
};

std::mutex g_lock;             // the script thread's work against UnlockOff on the plugin thread
bool g_used = false;           // the code was used in this launch
bool g_on = false;             // everything is open now
std::vector<Opened> g_opened;  // the records whose "locked" bit was taken off here
int g_position = 0;            // how far into the word the typing has got
bool g_down[26] = {};
unsigned long g_lastLook = 0;
bool g_saidOdd = false, g_saidPeople = false;

void Odd(const char* what) {
    if (g_saidOdd) return;
    g_saidOdd = true;
    Log("unlock: %s; nothing is opened", what);
}

bool GameIsInFront() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

// True in the frame the last letter of the word goes down.
bool WordTyped() {
    if (!GameIsInFront()) {
        g_position = 0;
        return false;
    }
    bool typed = false;
    for (int i = 0; i < 26; ++i) {
        const bool down = (GetAsyncKeyState('A' + i) & 0x8000) != 0;
        const bool pressed = down && !g_down[i];
        g_down[i] = down;
        if (!pressed) continue;
        if ('A' + i == kWord[g_position]) {
            if (++g_position == kWordLength) {
                g_position = 0;
                typed = true;
            }
        } else {
            g_position = 'A' + i == kWord[0] ? 1 : 0;
        }
    }
    return typed;
}

// Lab aid: a file "MP3Kex.unlock" next to the plugin counts as the word typed (a hidden game is never in front), in a
// game the lab started (lab.h LabGame).
bool AskedByFile() {
    if (!LabGame()) return false;
    wchar_t path[MAX_PATH];
    LogicFile(L"MP3Kex.unlock", path);
    return DeleteFileW(path) != 0;
}

// The game's unlock list, or null.
const uint8_t* UnlockList() {
    const uint8_t* code = (const uint8_t*)GetModuleHandleW(nullptr) + kAskCode;
    if (!IsGameMemory(code, kAskCodeLength) || FindPattern(code, code + kAskCodeLength, kAskCodeBytes).first != code) return nullptr;
    uint32_t pointerAt = 0, list = 0;
    memcpy(&pointerAt, code + kAskCodePointer, 4);
    if (!ReadMemory((const void*)(uintptr_t)pointerAt, &list) || !list) return nullptr;
    return (const uint8_t*)(uintptr_t)list;
}

// Walks the list and hands every record to `each`. False (and nothing handed over) when the list is not laid out
// as researched: every link must name the record it points to, and the links must add up to the list's own count.
template <typename Each>
bool Records(Each each) {
    const uint8_t* list = UnlockList();
    uint32_t chains = 0;
    uint16_t chainCount = 0, recordCount = 0;
    if (!list || !ReadMemory(list + kListChains, &chains) || !ReadMemory(list + kListChainCount, &chainCount) ||
        !ReadMemory(list + kListRecordCount, &recordCount))
        return false;
    if (!chains || !chainCount || chainCount > kMostChains || !recordCount || recordCount > kMostRecords) return false;
    if (!IsReadableMemory((const void*)(uintptr_t)chains, chainCount * 4u)) return false;
    std::vector<Opened> found;
    found.reserve(recordCount);
    for (int i = 0; i < chainCount; ++i) {
        uint32_t link = 0;
        memcpy(&link, (const uint8_t*)(uintptr_t)chains + i * 4, 4);
        while (link) {
            uint32_t name = 0, record = 0, recordName = 0;
            const uint8_t* at = (const uint8_t*)(uintptr_t)link;
            if (found.size() >= recordCount || !IsReadableMemory(at, kLinkBytes)) return false;
            memcpy(&name, at + kLinkName, 4);
            memcpy(&record, at + kLinkRecord, 4);
            memcpy(&link, at + kLinkNext, 4);
            uint8_t* recordAt = (uint8_t*)(uintptr_t)record;
            if (!record || !IsWritableMemory(recordAt, kRecordBytes)) return false;
            memcpy(&recordName, recordAt + kRecordName, 4);
            if (recordName != name) return false;
            found.push_back({recordAt, name});
        }
    }
    if (found.size() != recordCount) return false;
    for (const Opened& one : found) each(one);
    return true;
}

// Takes the "locked" bit off every record that has it.
void Open() {
    int opened = 0, all = 0;
    const bool ok = Records([&](const Opened& one) {
        ++all;
        if (!(one.record[kRecordFlags] & kLocked)) return;
        one.record[kRecordFlags] &= (uint8_t)~kLocked;
        g_opened.push_back(one);
        ++opened;
    });
    if (!ok) {
        Odd("the game's unlock list is not laid out as researched");
        return;
    }
    if (!g_on) Log("unlock: everything is open (%d of %d unlocks were locked) until the game is closed; this launch will not be kept in the profile", opened, all);
    else if (opened) Log("unlock: %d more unlock(s) opened", opened);
    g_on = true;
}

// Sets the bit again on the records it was taken off, as far as they are still in the game's list.
void Close(const char* why) {
    if (!g_on) return;
    int closed = 0;
    Records([&](const Opened& now) {
        for (const Opened& one : g_opened) {
            if (one.record != now.record || one.name != now.name) continue;
            now.record[kRecordFlags] |= kLocked;
            ++closed;
            break;
        }
    });
    Log("unlock: %d unlock(s) are locked again (%s)", closed, why);
    g_opened.clear();
    g_on = false;
}

// The code was typed: the profile copy comes first, and without it nothing is opened.
void Use() {
    if (g_used) return;
    wchar_t folder[MAX_PATH];
    LogicFile(L"", folder);
    ProfileGuardPlaces places;
    if (!ProfileGuardFind(folder, &places) || !ProfileGuardCopy(places)) {
        Log("unlock: the code was typed, but the profile could not be copied first, so nothing is opened");
        return;
    }
    g_used = true;
    Log("unlock: the code was typed");
}

}  // namespace

void UnlockWork(void* scriptThread, unsigned long nowMs) {
    std::unique_lock<std::mutex> lock(g_lock, std::try_to_lock);
    if (!lock.owns_lock()) return;
    // (The keyboard is looked at every 30 ms, not at every script's WAIT: 26 key reads a hundred times a second
    // were a good part of what the plugin cost in a frame.)
    static unsigned long typedAt = 0;
    bool asked = false;
    if (nowMs - typedAt >= 30) typedAt = nowMs, asked = WordTyped();
    const bool look = nowMs - g_lastLook >= kLookEveryMs;
    if (look) {
        g_lastLook = nowMs;
        if (LabOption("peek") && AskedByFile()) asked = true;
    }
    if (asked) Use();
    // Lab aid: how the game has its unlocks before anything is opened here, once.
    static bool counted = false;
    if (look && !g_used && !counted && LabOption("peek")) {
        int locked = 0, all = 0;
        counted = Records([&](const Opened& one) {
            ++all;
            if (one.record[kRecordFlags] & kLocked) ++locked;
        });
        if (counted) Log("unlock: lab count: %d of %d unlocks are locked", locked, all);
    }
    if (!g_used || (!look && !asked)) return;
    // Alone: the game itself counts one person in the session.
    const CommandResult people = Call(scriptThread, kGetNumberOfPlayers);
    if (!people.ok || people.Int() > 1) {
        if (!g_saidPeople) Log("unlock: %d people in the session; unlocks stay as the game has them", people.ok ? people.Int() : -1);
        g_saidPeople = true;
        Close("another person is in the session");
        return;
    }
    g_saidPeople = false;
    Open();
}

void UnlockOff() {
    std::lock_guard<std::mutex> lock(g_lock);
    Close("the session is no offline LAN one any more");
}

bool UnlockIsOn() { return g_on; }

}  // namespace kex
