#include "chat.h"

#include <windows.h>

#include <cstdint>
#include <cstring>

#include "gamecode.h"
#include "gamedata.h"
#include "log.h"

namespace kex {

namespace {

// Places in the game's program file (researched build). Each is checked byte by byte before it is used.
const uint32_t kWindowMethods = 0xE5FCBC;  // the method table every chat window carries
const uint32_t kLineSet = 0x7F60E0, kLinesUp = 0x621310, kWindowScrolled = 0x6213D0, kClock = 0x4EF7E0;
const char kLineSetBytes[] = "8B 44 24 14 56 8B F1 8B 4C 24 1C 89 8E EC 00 00 00 8B 8E E4 00 00 00 89 86 E8 00 00";
const char kLinesUpBytes[] = "83 EC 14 53 55 56 57 89 4C 24 20 8D B1 E4 00 00 00 C7 44 24 10 13 00 00 00 8D A4 24";
const char kWindowScrolledBytes[] = "56 8B F1 8B 86 D8 00 00 00 8B 88 20 01 00 00 8B 01 8B 90 B8 02 00 00 6A 00 6A 00 FF";
const char kClockBytes[] = "83 EC 0C D9 05 ?? ?? ?? ?? D9 7C 24 02 0F B7 44 24 02 0D 00 0C 00 00 89 44 24 04 D9";
const int kClockValue = 5;  // in the clock function: where it names the game's time (a float, in ms)

// The window: its list, its twenty lines, how many are in use, and when the last one arrived.
const int kWindowList = 0xD8, kWindowLines = 0xE0, kWindowFrame = 0x130, kWindowCount = 0x150, kWindowLastAt = 0x154;
const int kMostLines = 20, kWindowBytes = 0x15C;
const int kListBar = 0x120, kListMarks = 0x10C;
// A line: the text piece with the name.
const int kLineName = 0xDC, kLineBytes = 0xF0;
// Methods of a piece, by their place in its method table.
const int kShow = 0x134, kColourByNumber = 0x15C, kLaidOutA = 0x1A4, kLaidOutB = 0x1B4, kColourGet = 0x24C, kBarSet = 0x290;
const int kNameColour = 0x11;  // the number the game gives a player's name in the chat

#if defined(_WIN32) && !defined(_WIN64)
using LineSetFn = void (__thiscall*)(uint8_t* line, const char* name, const char* message, const char* scope, uint32_t colour, int rank, int extra);
using WindowFn = void (__thiscall*)(uint8_t* window);
using NoArgFn = void (__thiscall*)(uint8_t* piece);
using IntArgFn = void (__thiscall*)(uint8_t* piece, int value);
using PointerArgFn = void* (__thiscall*)(uint8_t* piece, void* value);
#else
using LineSetFn = void (*)(uint8_t*, const char*, const char*, const char*, uint32_t, int, int);
using WindowFn = void (*)(uint8_t*);
using NoArgFn = void (*)(uint8_t*);
using IntArgFn = void (*)(uint8_t*, int);
using PointerArgFn = void* (*)(uint8_t*, void*);
#endif

template <typename Fn>
Fn Method(uint8_t* piece, int place) {
    return (Fn)(*(void***)piece)[place / 4];
}

uint8_t* Pointer(const uint8_t* at) {
    uint32_t value = 0;
    return ReadMemory(at, &value) ? (uint8_t*)(uintptr_t)value : nullptr;
}

// The chat window that is loaded now, or null: the match's, else the lobby's.
uint8_t* Window() {
    static const uint32_t kNames[] = {PieceNameHash("UIChatWindow.HUD_Multiplayer"), PieceNameHash("UIChatWindow.MP")};
    const uint8_t* methods = (const uint8_t*)GetModuleHandleW(nullptr) + kWindowMethods;
    for (uint32_t name : kNames) {
        uint8_t* window = FindPiece(name);
        if (window && IsWritableMemory(window, kWindowBytes) && Pointer(window) == methods) return window;
    }
    return nullptr;
}

}  // namespace

bool ChatSay(const char* name, const char* message, bool team, int rank) {
    static bool saidOdd = false;
    uint8_t* window = Window();
    if (!window) return false;
    const uint8_t* lineSet = CheckedCode(kLineSet, kLineSetBytes);
    const uint8_t* linesUp = CheckedCode(kLinesUp, kLinesUpBytes);
    const uint8_t* scrolled = CheckedCode(kWindowScrolled, kWindowScrolledBytes);
    const uint8_t* clock = CheckedCode(kClock, kClockBytes);
    uint8_t* list = Pointer(window + kWindowList);
    uint8_t* frame = Pointer(window + kWindowFrame);
    uint32_t count = 0, clockAt = 0;
    float gameTime = 0;
    if (!lineSet || !linesUp || !scrolled || !clock || !list || !frame || !ReadMemory(window + kWindowCount, &count) || count > 1000 ||
        !IsWritableMemory(list, kListMarks + 1) || !Pointer(list + kListBar) || !ReadMemory(clock + kClockValue, &clockAt) ||
        !ReadMemory((const void*)(uintptr_t)clockAt, &gameTime)) {
        if (!saidOdd) Log("chat: the game's chat window is not as researched; bots stay silent");
        saidOdd = true;
        return false;
    }
    // A full window moves every line up by one, as the game does it, and the last line is the new one.
    if (count >= (uint32_t)kMostLines) ((WindowFn)linesUp)(window);
    uint8_t* line = Pointer(window + kWindowLines + 4 * (count >= (uint32_t)kMostLines ? kMostLines - 1 : (int)count));
    uint8_t* nameText = line && IsWritableMemory(line, kLineBytes) ? Pointer(line + kLineName) : nullptr;
    if (!nameText || !IsReadableMemory(nameText, 4)) return false;
    // The colour the game gives a player's name, taken from the game itself.
    uint32_t colour = 0xFFFFFFFFu;
    Method<IntArgFn>(nameText, kColourByNumber)(nameText, kNameColour);
    Method<PointerArgFn>(nameText, kColourGet)(nameText, &colour);
    ((LineSetFn)lineSet)(line, name, message, team ? "[TEAM]" : "[GLOBAL]", colour, rank, 0);
    // What the window does after it has taken a player's line: show itself, lay the list out again, scroll to the
    // end, count the line and note the time (it hides again five seconds later).
    Method<IntArgFn>(frame, kShow)(frame, 1);
    Method<IntArgFn>(list, kShow)(list, 1);
    uint8_t* bar = Pointer(list + kListBar);
    Method<IntArgFn>(bar, kBarSet)(bar, 0);
    list[kListMarks] |= 1;
    Method<NoArgFn>(list, kLaidOutA)(list);
    Method<NoArgFn>(list, kLaidOutB)(list);
    ((WindowFn)scrolled)(window);
    WriteMemory(window + kWindowCount, count + 1);
    WriteMemory(window + kWindowLastAt, (int32_t)gameTime);
    return true;
}

}  // namespace kex
