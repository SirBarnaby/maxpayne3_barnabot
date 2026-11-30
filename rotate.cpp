#include "rotate.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>

#include "gamecode.h"
#include "lab.h"
#include "lobby.h"
#include "log.h"

namespace kex {

namespace {

const int kStateLobby = 7, kStateStarting = 8, kStateMatchStarted = 9;
const unsigned kEnter = 28, kDown = 208;  // DirectInput key numbers
const DWORD kFirstMs = 20000;   // from the end of the match to the first Enter
const DWORD kPageMs = 5000;     // a result page, and the vote screen, need this long before they take a key
const DWORD kDownMs = 1500;
const DWORD kAgainMs = 120000;  // a lobby that still waits this long after the vote gets another Enter

bool AskKey(unsigned key) {
    wchar_t path[MAX_PATH];
    LabPath(L"MP3Kex.key", path);
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;  // a key request is already waiting
    char text[16];
    const int length = snprintf(text, sizeof text, "%u 100", key);
    DWORD written = 0;
    WriteFile(file, text, (DWORD)length, &written, nullptr);
    CloseHandle(file);
    return true;
}

// True when the lobby is the host lobby (see solo.cpp): there is no vote there, Enter on its first row starts the match.
bool HostLobbyNow() {
    unsigned char* list = LobbyModeRecord();
    uint16_t matches = 0;
    return list && ReadMemory(list + kModeMatches, &matches) && matches == 1;
}

}  // namespace

void RotateTick() {
    const bool on = LabOption("rotate") && LabOption("background");  // asked again every time: the lab may drop the word
    static bool lobbySeen = false, played = false;
    static int step = -1;  // -1: not on the pages after a match
    static int downs = 0;
    static DWORD nextAt = 0;
    if (!on) return;
    const int state = LobbyState();
    const DWORD now = GetTickCount();
    // A match has been played when the lobby went on to "starting" or "started"; those two pass quickly, so the
    // state the lobby has during a match (0) counts as well once a lobby was seen.
    if (state == kStateStarting || state == kStateMatchStarted || (state == 0 && lobbySeen)) played = true;
    if (state != kStateLobby) {
        step = -1;
        return;
    }
    lobbySeen = true;
    if (step < 0) {
        if (!played) return;  // the lobby before the first match: the lab chooses there
        played = false;
        step = 0;
        const bool hostLobby = HostLobbyNow();
        downs = hostLobby ? 0 : (int)(now / 16 % 3);
        nextAt = now + kFirstMs;
        if (hostLobby) Log("rotate: the match is over; Enter on the two result pages, then Enter on LAUNCH GAME");
        else Log("rotate: the match is over; Enter on the two result pages, then a vote for map %d of 3", downs + 1);
        return;
    }
    if ((LONG)(now - nextAt) < 0) return;
    // Steps 0 and 1: Enter on a result page. Then `downs` times Down, then Enter: the vote. After that Enter again
    // now and then for as long as the lobby waits.
    const int voteStep = 2 + downs;
    if (!AskKey(step < 2 || step >= voteStep ? kEnter : kDown)) return;
    if (step == voteStep) Log("rotate: voted");
    if (step > voteStep) Log("rotate: the lobby still waits; Enter again");
    nextAt = now + (step < 2 ? kPageMs : step < voteStep ? kDownMs : kAgainMs);
    ++step;
}

}  // namespace kex
