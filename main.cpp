// Max Payne 3 KEX, stage 4: a bot that joins a LAN match as a player, in a match that starts with one human.
//
// What this build does:
//   - keeps the stage 1 log: executable build, command line, modules, and every network endpoint the game opens;
//   - in LAN mode, logs the lobby's state and the chosen mode's player limits when they change (lobby.h, read-only);
//   - while the game is in its own LAN mode and has stayed off the network, lets a mode start with one player
//     (solo.h). That is the only change to the game's behaviour: one number in the chosen mode's record, put back
//     the moment the session stops being an offline LAN one;
//   - in a running offline LAN match, creates one of the game's own AI fighters next to the player, arms it and tells
//     it to fight (body.h), from the game's script thread (scripttick.h). A test: everything it sees goes to the log;
//   - with the lab option "join", that fighter takes a player slot of the match (bridge.h), so the mode script
//     treats it as a player: score, death, respawn.
// The bot's body and the bridge live in a second library, MP3KexLogic.dll, that is loaded again whenever its file
// changes (hostapi.h), so a new build can be tried without starting the game again.
//   - keeps the game off Rockstar's servers by itself (offline.h): the game's own Social Club offline switch, and a
//     guard that lets the game's network calls reach only this computer and the local network.
// No game code or file is patched.
// F9 writes a numbered marker line into the log. The plugin makes no sound.
#include <windows.h>

#include "crashlog.h"
#include "exeinfo.h"
#include "ghost.h"
#include "lab.h"
#include "lobby.h"
#include "logichost.h"
#include "log.h"
#include "netwatch.h"
#include "offline.h"
#include "playlist.h"
#include "quiet.h"
#include "rotate.h"
#include "scripttick.h"
#include "profileguard.h"
#include "session.h"
#include "solo.h"

namespace {

const char kVersion[] = "1.2.0 (bot brain rework: run and gun, rolls, awareness, health like a player, sparse chat with answers, speed, big-match and match-end crash fixes)";
HMODULE g_self = nullptr;
LONG g_started = 0;

bool GameIsInFront() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

void LogLanMode() {
    static int logged = -2;
    int mode = kex::LanMode();
    if (mode == logged) return;
    logged = mode;
    kex::Log("LAN mode: %s", mode == 1 ? "ON (the game is in its LAN menu or a LAN match)" : mode == 0 ? "off" : "unknown");
}

// Everything runs on this thread, so the game's own start is not delayed by a single file read.
DWORD WINAPI Watch(LPVOID) {
    kex::Log("Max Payne 3 KEX %s", kVersion);
    kex::QuietInit(g_self);
    SYSTEMTIME now;
    GetLocalTime(&now);
    kex::Log("local time: %04d-%02d-%02d %02d:%02d:%02d", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    bool knownBuild = kex::LogExeIdentity();
    kex::LogCommandLine();
    kex::LogModules("at start");
    kex::LogRockstarProcesses();
    kex::SessionInit(knownBuild);
    kex::LobbyInit(knownBuild);
    kex::PlaylistInit(knownBuild);
    if (kex::LabOption("nobody")) kex::Log("lab: no bot body in this run");
    else kex::ScriptTickInit(knownBuild, kex::LogicWork);

    const DWORD kTickMs = 25, kSessionMs = 100, kSampleMs = 1000, kHeartbeatMs = 60000, kLateModulesMs = 45000;
    DWORD sinceSession = 0, sinceSample = kSampleMs, sinceBeat = 0, uptime = 0;
    bool lateModules = false, keyWasDown = false, bridgeWanted = false;
    int marks = 0;

    for (;;) {
        Sleep(kTickMs);
        sinceSession += kTickMs;
        sinceSample += kTickMs;
        sinceBeat += kTickMs;
        uptime += kTickMs;

        kex::GhostTick();
        bool keyDown = (GetAsyncKeyState(VK_F9) & 0x8000) != 0;
        if (keyDown && !keyWasDown && GameIsInFront()) {
            kex::Log("MARK %d (F9 pressed)", ++marks);
        }
        keyWasDown = keyDown;

        if (sinceSample >= kSampleMs) {
            sinceSample = 0;
            kex::NetWatchSample();
            kex::OfflineTick();
        }
        if (sinceSession >= kSessionMs) {
            sinceSession = 0;
            LogLanMode();
            kex::LobbyTick();
            kex::RotateTick();
            kex::SoloTick();
            kex::PlaylistTick();
            int work = kex::ScriptTickUpdate();
            if (work) bridgeWanted = work > 0;
            kex::LogicHostTick(bridgeWanted);
            kex::ScriptTickWatch();
        }
        if (!lateModules && uptime >= kLateModulesMs) {
            lateModules = true;
            kex::LogModules("after 45 s");
            kex::LogRockstarProcesses();
        }
        if (sinceBeat >= kHeartbeatMs) {
            sinceBeat = 0;
            kex::Log("alive, %d remote connection(s) opened so far, %d completed; offline switch %s, %d internet call(s) refused",
                     kex::NetWatchRemoteCount(), kex::NetWatchEstablishedCount(), kex::OfflineSwitchOn() ? "on" : "off", kex::OfflineRefusals());
        }
    }
}

// A launch that used the unlock code left a copy of the profile to put back (profileguard.h).
void PutProfileBack(bool quiet) {
    wchar_t folder[MAX_PATH];
    DWORD length = GetModuleFileNameW(g_self, folder, MAX_PATH);
    while (length && folder[length - 1] != L'\\') --length;
    folder[length] = 0;
    kex::ProfileGuardPlaces places;
    if (length && kex::ProfileGuardFind(folder, &places)) kex::ProfileGuardPutBack(places, quiet);
}

void Start() {
    if (InterlockedExchange(&g_started, 1)) return;
    kex::LogOpen(g_self);
    PutProfileBack(false);  // before the game reads its profile
    kex::LabInit(g_self);
    kex::OfflineInit(g_self);  // before the game reads its command line and starts Social Club
    // A fault in the game writes where it happened into the log (a crash the owner meets in normal play can be
    // looked at afterwards); lab word nocrashlog leaves it out.
    if (!kex::LabOption("nocrashlog")) kex::CrashLogInit();
    kex::GhostInit();  // before the game creates its input devices
    CloseHandle(CreateThread(nullptr, 0, Watch, nullptr, 0, nullptr));
}

}  // namespace

// Ultimate ASI Loader calls this right after loading the plugin, outside the Windows loader lock.
extern "C" __declspec(dllexport) void InitializeASI() { Start(); }

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = self;
        DisableThreadLibraryCalls(self);
    } else if (reason == DLL_PROCESS_DETACH && g_started) {
        PutProfileBack(true);  // the game is closing: its last save is on disk by now
    }
    return TRUE;
}
