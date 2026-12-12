// Max Payne 3 KEX: the lab's split words (lab.h): one match carries both arms of an A/B test. Part of the logic
// library; the stand-in game (sim/) builds it too, so a split run there splits the bots the way the lab's does.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>

#include "lab.h"
#include "log.h"
#include "paths.h"

namespace kex {

namespace {
int g_labSlot = 0;  // the bot whose work is under way (LabBot), 0 = none
// The lab's split words (lab.h), read from the lab's file once at load: the plugin hands out one word at a time, and
// the logic library needs every "<word>-a" .. "<word>-f" of the run. (Read from the file, they act even past the
// 199 characters an older plugin takes in.)
struct SplitWord {
    char word[48];
    uint8_t letters;  // bit n: "<word>-<'a' + n>" was given
    bool toldOutside;
};
SplitWord g_splits[8];
int g_splitCount = 0;
void AddSplit(const char* word, int letter) {
    for (int i = 0; i < g_splitCount; ++i) {
        if (!strcmp(g_splits[i].word, word)) {
            g_splits[i].letters |= (uint8_t)(1u << letter);
            return;
        }
    }
    if (g_splitCount == (int)(sizeof g_splits / sizeof g_splits[0])) return;
    SplitWord& one = g_splits[g_splitCount++];
    snprintf(one.word, sizeof one.word, "%s", word);
    one.letters = (uint8_t)(1u << letter);
    one.toldOutside = false;
}
}  // namespace

// The words of the lab's file the way the plugin reads them (lab.cpp: lower case; letters, digits and '-').
void ReadSplitWords() {
    wchar_t path[260];
    LogicFile(L"MP3Kex.quiet", path);
    FILE* file = _wfopen(path, L"rb");
    if (!file) return;
    char text[2048] = {};
    const size_t got = fread(text, 1, sizeof text - 1, file);
    fclose(file);
    char word[64];
    size_t n = 0;
    for (size_t i = 0; i <= got; ++i) {
        char c = i < got ? text[i] : ' ';
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-') {
            if (n < sizeof word - 1) word[n++] = c;
            continue;
        }
        if (n >= 3 && word[n - 2] == '-' && word[n - 1] >= 'a' && word[n - 1] <= 'f') {
            word[n - 2] = 0;
            AddSplit(word, word[n - 1] - 'a');
        }
        n = 0;
    }
    for (int i = 0; i < g_splitCount; ++i) {
        Log("lab: split word %s: letters 0x%02X (a/b split the bots by bit 0 of the slot, c/d by bit 1, e/f by bit 2)", g_splits[i].word, g_splits[i].letters);
    }
}
namespace {
bool SplitActs(SplitWord& split, int slot) {
    for (int n = 0; n < 6; ++n) {
        if ((split.letters >> n & 1) && LabSplitOn(n, slot)) return true;
    }
    return false;
}
}  // namespace

// (The table lab.h and tools/scorecard.py give for 7 bots: a = slots 1 3 5 7, c = 2 3 6 7, e = 4 5 6 7.)
static_assert(LabSplitOn(0, 1) && LabSplitOn(0, 7) && !LabSplitOn(0, 2) && LabSplitOn(1, 2) && !LabSplitOn(1, 3));
static_assert(LabSplitOn(2, 2) && LabSplitOn(2, 3) && !LabSplitOn(2, 4) && LabSplitOn(3, 4) && LabSplitOn(3, 1));
static_assert(LabSplitOn(4, 4) && LabSplitOn(4, 7) && !LabSplitOn(4, 3) && LabSplitOn(5, 3) && !LabSplitOn(0, 0));

int LabBotSwap(int slot) {
    const int before = g_labSlot;
    g_labSlot = slot;
    return before;
}

void LabLogArms(const char* name, unsigned slot) {
    if (!g_splitCount) return;
    char arms[256] = "";
    int used = 0;
    for (int i = 0; i < g_splitCount && used < (int)sizeof arms - 64; ++i) {
        used += snprintf(arms + used, sizeof arms - used, "%s%s=%s", i ? ";" : "", g_splits[i].word, SplitActs(g_splits[i], (int)slot) ? "on" : "off");
    }
    Log("lab: split arms of %s (slot %u): %s", name, slot, arms);
}

int LabFirstSplitArm(unsigned slot) { return g_splitCount ? (SplitActs(g_splits[0], (int)slot) ? 1 : 0) : -1; }

bool LabOption(const char* word) {
    if (HostLabOption(word)) return true;
    for (int i = 0; i < g_splitCount; ++i) {
        SplitWord& split = g_splits[i];
        if (strcmp(split.word, word) != 0) continue;
        if (g_labSlot > 0) return SplitActs(split, g_labSlot);
        if (!split.toldOutside) Log("lab: split word %s was asked outside a bot's work: counted as not given there", word);
        split.toldOutside = true;
        return false;
    }
    return false;
}
}  // namespace kex
