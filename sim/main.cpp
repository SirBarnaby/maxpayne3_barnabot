// Max Payne 3 KEX stand-in game: one match of the logic library's bots in the stand-in world (sim.h).
//
// Usage: kexsim [--seconds N] [--level N] [--folder DIR] [--seed N] [--skill WORD] [--frame-ms N] [--tick-ms N] [words...]
// --frame-ms: the game's time step a frame (33); --tick-ms: the steps of the clock the logic reads (0: every ms; the
// system's GetTickCount steps 15.6 ms, the lab's fastclock N times that).
// The words are lab words, as the lab's file gives them ("bots7 trace longhold-a"): the logic library reads them
// from MP3Kex.quiet in the folder, split words included (labsplit.cpp). The plugin log goes to <folder>/MP3Kex.full.log
// and the trace (lab word trace) beside it, so tools/scorecard.py reads a stand-in run the way it reads a lab run.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include <limits.h>
#include <stdlib.h>
#include <unistd.h>

#include "lab.h"
#include "log.h"
#include "nav.h"
#include "settings.h"
#include "sim.h"
#include "squad.h"

namespace kex {
bool HostLabOption(const char* word) { return sim::g_words.count(word) > 0; }
}  // namespace kex

int main(int argc, char** argv) {
    int seconds = 600, level = 40, seed = 1, frameArg = 33, tickArg = 0;
    // The lab's own MP3Kex.ini asks for the hardest skill (r576c's settings line); the rest of it is the defaults.
    std::string skill = "newyorkminute";
    std::vector<std::string> words;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--level") && i + 1 < argc) level = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc) seed = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--folder") && i + 1 < argc) sim::g_folder = std::string(argv[++i]) + "/";
        else if (!strcmp(argv[i], "--skill") && i + 1 < argc) skill = argv[++i];
        else if (!strcmp(argv[i], "--frame-ms") && i + 1 < argc) frameArg = std::max(1, atoi(argv[++i]));
        else if (!strcmp(argv[i], "--tick-ms") && i + 1 < argc) tickArg = std::max(0, atoi(argv[++i]));
        else words.emplace_back(argv[i]);
    }
    sim::g_random.seed((unsigned)seed);
    // (Folders and files by the library, not the shell: a folder name is never read as a command.)
    std::error_code failed;
    std::filesystem::create_directories(sim::g_folder + "nav", failed);
    if (!failed) std::filesystem::create_directories(sim::g_folder + "walk", failed);
    if (failed) return 2;
    // The settings file is read from the working folder (the stand-in's module name has no folder), so work in DIR.
    char whole[PATH_MAX];
    if (!realpath(sim::g_folder.c_str(), whole) || chdir(whole) != 0) return 2;
    sim::g_folder = std::string(whole) + "/";
    {
        FILE* ini = fopen("MP3Kex.ini", "wb");
        if (!ini) return 2;
        fprintf(ini, "bots = 7\nskill = %s\n", skill.c_str());
        fclose(ini);
    }
    // The level's nav data, from the repository's nav folder (the lab ships the same files).
    const std::string nav = std::string(KEXSIM_ROOT) + "/nav/level" + std::to_string(level) + ".nav";
    std::filesystem::copy_file(nav, sim::g_folder + "nav/" + std::filesystem::path(nav).filename().string(),
                               std::filesystem::copy_options::overwrite_existing, failed);
    if (failed) fprintf(stderr, "kexsim: no nav data %s\n", nav.c_str());
    {
        FILE* quiet = fopen((sim::g_folder + "MP3Kex.quiet").c_str(), "wb");
        std::string line = "hands-off run";
        for (const auto& w : words) line += " " + w, sim::g_words.insert(w);
        if (quiet) fputs(line.c_str(), quiet), fclose(quiet);
    }
    sim::g_log = fopen((sim::g_folder + "MP3Kex.full.log").c_str(), "wb");
    {
        FILE* request = fopen((sim::g_folder + "request.txt").c_str(), "wb");
        if (request) {
            fputs("launch 12", request);
            for (const auto& w : words) fprintf(request, " %s", w.c_str());
            fputs("\n", request), fclose(request);
        }
    }
    kex::Log("logic: build of stand-in game");
    kex::SettingsInit(nullptr);
    kex::SettingsNow();  // logs the settings line, as the lab's log has it
    kex::ReadSplitWords();
    sim::g_world.level = level;
    sim::Body& human = sim::g_world.bodies[sim::g_world.human];
    human.handle = sim::g_world.human, human.name = "human", human.exists = true;
    // A frame every 33 ms (the lab's game draws 21-40 a second), the bots' work every 250 ms as the game's script tick
    // gives it (scripttick.cpp kWorkEveryMs; the lab's perf lines: "squad ... 3-4 a second").
    const unsigned long frameMs = (unsigned long)frameArg, tickMs = (unsigned long)tickArg, workMs = 250;
    unsigned long workedAt = 0;
    bool spawnsRead = false;
    for (unsigned long t = 1000; t < 1000 + (unsigned long)seconds * 1000; t += frameMs) {
        sim::g_now = t;
        if (!spawnsRead && kex::NavReady()) {
            for (int p = 0; p < kex::NavPoints(); p += 7) {
                const kex::Spot at = kex::NavSpot(p);
                sim::g_world.spawns.insert(sim::g_world.spawns.end(), {at.x, at.y, at.z});
            }
            sim::Respawn(human);
            spawnsRead = true;
        }
        sim::WorldFrame(frameMs / 1000.0f);
        const unsigned long now = tickMs ? t / tickMs * tickMs : t;  // (the clock the logic reads)
        kex::SquadFrame(nullptr, now);
        if (now - workedAt >= workMs) workedAt = now, kex::SquadWork(nullptr, now);
    }
    kex::Log("sim: match over after %d s", seconds);
    kex::SquadSummary();
    std::vector<std::pair<unsigned long, uint32_t>> most;
    for (const auto& [hash, n] : sim::g_world.unknown) most.emplace_back(n, hash);
    std::sort(most.rbegin(), most.rend());
    fprintf(stderr, "kexsim: %lu call(s) of commands the stand-in does not answer; most called:", sim::g_world.unknownCalls);
    for (size_t i = 0; i < most.size() && i < 25; ++i) fprintf(stderr, " %08X:%lu", most[i].second, most[i].first);
    fprintf(stderr, "\n");
    for (const auto& [handle, b] : sim::g_world.bodies) {
        if (b.slot && b.exists) fprintf(stderr, "kexsim: %s kills %d deaths %d\n", b.name.c_str(), b.kills, b.deaths);
    }
    if (sim::g_log) fclose(sim::g_log);
    return 0;
}
