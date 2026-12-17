#include "tour.h"

#include <windows.h>

#include <cstdio>
#include <cstring>

#include "command.h"
#include "gamecode.h"
#include "gamedata.h"
#include "lab.h"
#include "log.h"
#include "paths.h"
#include "squad.h"
#include "survey.h"

namespace kex {

namespace {

const uint32_t kGetIndexOfCurrentLevel = 0x6F203C6E;
const unsigned long kStartAfterMs = 10000;  // into a match before its survey starts (the human there, the level loaded)
const int kMostLevels = 32;
const int kMostMatches = 6;  // a level that got nowhere in this many matches is left
const int kOptionLocation = 0, kOptionDuration = 1;  // option numbers (gamedata.h ModeOption)
const int kMapsInList = 18;  // the LAN maps in MATCH SETTINGS' list (MP3Kex.tour: places 0 to 17)

struct TourLevel {
    int level = 0, location = 0;
    SurveyBox box;
    long rows = 0;  // rows done
    int matches = 0;
    bool done = false;
};

struct Tour {
    // From the files:
    TourLevel levels[kMostLevels];
    int count = 0;
    int duration = -1;
    bool on = false;
    int visit = -1;  // lab: the next match goes to this map of the list instead (MP3Kex.goto), -1: none
    bool visitWord = false;  // ... asked by a lab word mapN: every match of the run goes there (Load)
    // This run:
    bool matchLive = false, tried = false, lobbyRead = false;
    unsigned long liveSince = 0;
    int surveying = -1;  // the tour level whose survey runs
    int nextLogged = -1;
    bool allLogged = false;
};
Tour g_tour;

void ProgressPath(wchar_t* path) {
    LogicFolder(L"traces", path);
    const size_t length = wcsnlen(path, MAX_PATH);
    if (length < MAX_PATH) swprintf(path + length, MAX_PATH - length, L"tour.txt");
}

// Reads MP3Kex.tour and traces\tour.txt again (no tour without the first), and the lab's MP3Kex.goto: a map's place
// in the list that the next match goes to once, between two of the tour's (a test on a level the tour has done).
// Neither counts in a game the lab did not start (lab.h LabGame).
void Load() {
    g_tour.count = 0;
    g_tour.duration = -1;
    g_tour.on = false;
    g_tour.visit = -1;
    if (!LabGame()) return;
    wchar_t path[MAX_PATH];
    LogicFile(L"MP3Kex.goto", path);
    FILE* file = _wfopen(path, L"r");
    if (file) {
        if (fscanf(file, "%d", &g_tour.visit) != 1) g_tour.visit = -1;
        fclose(file);
    }
    // (Lab word mapN, N the map's place in the list: every match of the run on that map, so that two runs of a change
    // are judged on the same level. The first match's map was chosen at random each launch: plan P0, 2026-12-10.)
    g_tour.visitWord = false;
    for (int i = 0; i < kMapsInList && g_tour.visit < 0; ++i) {
        char word[8];
        snprintf(word, sizeof word, "map%d", i);
        if (LabOption(word)) g_tour.visit = i, g_tour.visitWord = true;
    }
    LogicFile(L"MP3Kex.tour", path);
    file = _wfopen(path, L"r");
    if (!file) return;
    char line[256];
    while (fgets(line, sizeof line, file)) {
        if (line[0] == '#') continue;
        int duration = -1;
        if (sscanf(line, "duration %d", &duration) == 1) {
            g_tour.duration = duration;
            continue;
        }
        TourLevel l;
        if (g_tour.count < kMostLevels && sscanf(line, "%d %d %f %f %f %f %f %f %f %f", &l.level, &l.location, &l.box.x0, &l.box.y0, &l.box.x1, &l.box.y1,
                                                 &l.box.step, &l.box.ztop, &l.box.zbottom, &l.box.msPerTurn) >= 9)
            g_tour.levels[g_tour.count++] = l;
    }
    fclose(file);
    ProgressPath(path);
    if ((file = _wfopen(path, L"r"))) {
        int level = 0, matches = 0, done = 0;
        long rows = 0;
        while (fgets(line, sizeof line, file)) {
            if (sscanf(line, "%d %ld %d %d", &level, &rows, &matches, &done) != 4) continue;
            for (int i = 0; i < g_tour.count; ++i)
                if (g_tour.levels[i].level == level) g_tour.levels[i].rows = rows, g_tour.levels[i].matches = matches, g_tour.levels[i].done = done != 0;
        }
        fclose(file);
    }
    g_tour.on = true;
}

void Save() {
    wchar_t path[MAX_PATH];
    ProgressPath(path);
    FILE* file = _wfopen(path, L"w");
    if (!file) return;
    for (int i = 0; i < g_tour.count; ++i) {
        const TourLevel& l = g_tour.levels[i];
        fprintf(file, "%d %ld %d %d\n", l.level, l.rows, l.matches, l.done ? 1 : 0);
    }
    fclose(file);
}

int Find(int level) {
    for (int i = 0; i < g_tour.count; ++i)
        if (g_tour.levels[i].level == level) return i;
    return -1;
}

// The survey the tour started has ended: what it got done.
void Ended() {
    TourLevel& l = g_tour.levels[g_tour.surveying];
    const long rows = SurveyRowsDone();
    const bool progress = rows > l.rows;
    if (rows > l.rows) l.rows = rows;
    ++l.matches;
    l.done = SurveyComplete() || (!progress && l.matches >= kMostMatches);
    Log("tour: level %d: %ld row(s) done after %d match(es)%s", l.level, l.rows, l.matches,
        SurveyComplete() ? ", all done" : l.done ? "; left, as it got nowhere" : "");
    g_tour.surveying = -1;
    Save();
}

}  // namespace

void TourStep(void* scriptThread, unsigned long now) {
    if (g_tour.surveying >= 0 && !SurveyRunning()) Ended();
    const bool live = SquadMatchRunning(now);
    if (live && !g_tour.matchLive) {
        // A match began (or the library came back into one): the tour is read again. A visit asked for is done.
        g_tour.liveSince = now;
        g_tour.tried = false;
        g_tour.lobbyRead = false;
        if (g_tour.visit >= 0 && !g_tour.visitWord) {
            wchar_t path[MAX_PATH];
            LogicFile(L"MP3Kex.goto", path);
            _wremove(path);
            Log("tour: the visit to map %d of the list is under way; the tour goes on after it", g_tour.visit);
        }
        if (g_tour.surveying < 0) Load();
    }
    g_tour.matchLive = live;
    if (!live || g_tour.tried || !g_tour.on || !scriptThread || SurveyRunning() || now - g_tour.liveSince < kStartAfterMs) return;
    g_tour.tried = true;
    const int level = Call(scriptThread, kGetIndexOfCurrentLevel).Int();
    const int at = Find(level);
    if (at < 0 || g_tour.levels[at].done) {
        Log("tour: level %d %s", level, at < 0 ? "is not on the tour" : "is done already");
        return;
    }
    const TourLevel& l = g_tour.levels[at];
    if (SurveyStart(l.box, level, now, l.rows)) g_tour.surveying = at;
}

void TourLobby(uint32_t manager, uint32_t list) {
    if (GameLobbyState() <= 0) return;
    if (!g_tour.lobbyRead && g_tour.surveying < 0) {  // (once each time the lobby is back)
        g_tour.lobbyRead = true;
        Load();
    }
    if (!g_tour.on && g_tour.visit < 0) return;
    int next = -1;
    for (int i = 0; i < g_tour.count && next < 0; ++i)
        if (!g_tour.levels[i].done) next = i;
    if (next < 0 && g_tour.visit < 0) {
        if (!g_tour.allLogged) Log("tour: every level on the tour is surveyed");
        g_tour.allLogged = true;
        return;
    }
    uint8_t* match = ListCurrentMatch(list);
    int32_t mode = 0, values = 0;
    if (!match || !ReadMemory(match + kMatchMode, &mode) || !ReadMemory(match + kMatchValueCount, &values)) return;
    int place = -1;
    bool set = false;
    const int location = g_tour.visit >= 0 ? g_tour.visit : g_tour.levels[next].location;
    if (ModeOption(manager, mode, kOptionLocation, &place) && place >= 0 && place < values) {
        int32_t value = -1;
        uint8_t* at = match + kMatchValues + place * 4;
        set = ReadMemory(at, &value) && (value == location || WriteMemory(at, (int32_t)location));
    }
    if (g_tour.duration >= 0 && ModeOption(manager, mode, kOptionDuration, &place) && place >= 0 && place < values)
        WriteMemory(match + kMatchValues + place * 4, (int32_t)g_tour.duration);
    if (g_tour.visit >= 0) {
        if (g_tour.nextLogged != -2 - g_tour.visit) Log("tour: the next match %s map %d of the list (a visit)", set ? "goes to" : "could not be set to", g_tour.visit);
        g_tour.nextLogged = -2 - g_tour.visit;
    } else if (next != g_tour.nextLogged) {
        g_tour.nextLogged = next;
        Log("tour: the next match %s level %d (map %d of the list), %ld row(s) of it done", set ? "goes to" : "could not be set to", g_tour.levels[next].level,
            g_tour.levels[next].location, g_tour.levels[next].rows);
    }
}

}  // namespace kex
