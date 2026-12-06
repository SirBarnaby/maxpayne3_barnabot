#include "worldwatch.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "bridge.h"
#include "gamecode.h"
#include "gamedata.h"
#include "lab.h"
#include "log.h"

namespace kex {

namespace {

// The tree's first place, as the game's own "put a thing into the tree" (exe+715030) reads it: "mov ecx, [first]" at
// +4. (Its "take a thing out" follows at exe+715050; the match's clear, exe+714FD0, walks the tree from the same word.)
const uint32_t kTreeAdd = 0x715030;
const char kTreeAddBytes[] = "8B 44 24 08 8B 0D ?? ?? ?? ?? 56 8B 74 24 08 50 56 E8 ?? ?? ?? ?? 89 46 6C 5E C2 08";
// A place of the tree, as the game's own walk through it (exe+8022B0) reads it: four smaller places from +0x10 on, and
// at +0x24 the holder of its entries (+4 how many, +0xC where they are): 32 bytes an entry, the thing at +0xC.
const int kPlaceInner = 0x10, kPlaceEntries = 0x24, kEntriesCount = 0x4, kEntriesAt = 0xC, kEntryBytes = 0x20, kEntryThing = 0xC;
// A thing: the number of its model (+0x66, 16 bits, as exe+3011A3 reads it) and its place in the tree (+0x6C, set by the
// tree's "put in" and set to -1 by its "take out"). A body's own fields are the bridge's (bridge.h: kPedEventId and the
// rest).
const int kThingModel = 0x66, kThingInTree = 0x6C;
// A thing of the object family hung on another (a gun in a hand): how it hangs in the low four bits of +0x352 (2 and up:
// on something) and what it hangs on at +0x2F4, as the game's own "which body is this object hung on" (native
// 0x72ADF3FC, exe+497D80) reads them.
const int kThingHangs = 0x352, kThingHangsOn = 0x2F4;
// A corpse stand-in (CDummyPed: the light thing the game lays down in place of a body) may keep a body behind it at
// +0x1A8, which its destructor (exe+33DFB0) stops and lets go; its event id is at +0x444 (the game's own "stand-in of
// this event id", exe+33CEA0, compares that word).
const int kStandInBody = 0x1A8, kStandInEventId = 0x444;
// The tree's number of levels below its first place (+0x5C), as the game's own "the place of this handle" (exe+801C70,
// which its "take a thing out" uses) reads it. A handle: the low four bits say how many levels down, the bits from 12 up
// which of the four smaller places to take at each level (two bits a level, the deepest level in the lowest bits).
const int kTreeLevels = 0x5C;
const uint32_t kOutOfTree = 0xFFFFFFFFu;
const int kMostPlaces = 8192, kMostThings = 6000, kMostAstrayLines = 12;  // (a line for each of the first few astray things of a match)
// What the watch logs of a body nobody holds besides the bridge's fields: its health (+0x358, a float, as the game's own
// "make a body" command reads it) and its second flags word (+0x28).
const int kBodyHealth = 0x358, kThingFlags2 = 0x28;
const int kMostUnheldLines = 40;  // (lines about bodies nobody holds a match)
const unsigned long kLookEveryMs = 250, kSummaryEveryMs = 60000;

// (Read once: a copy of the library lives with the lab words it started with.)
bool Enabled() {
    static const bool on = LabGame() && LabOption("worldwatch");
    return on;
}

// A class of the game's things, by its method table: its name (from the table's own type record) and how many of them
// the last look counted. A destroyed thing has the table of the class everything is built on (rage's datBase): the
// game's destructors put back each base class's table in turn.
struct Kind {
    uint32_t table = 0;
    char name[40] = "";
    bool destroyed = false;
    bool hangs = false;    // of the object family, which can hang on other things
    bool body = false;     // a CPed: a fighter's body that is not the player's own (a CPlayerPed)
    bool ped = false;      // any body (its class name has "Ped" in it): it has an event id and health
    bool standIn = false;  // a corpse stand-in (CDummyPed)
    bool shown = false;    // the first words of one of them were logged in this match
    int count = 0;
    int likeCrash = 0;     // how many of them start with the words of the crash records' destroyed thing
    int astray = 0;        // how many of them sit at a place of the list that their handle does not lead to
};
Kind g_kinds[96];
int g_kindCount = 0;

void ClassName(uint32_t table, char* out, size_t size) {
    out[0] = 0;
    uint32_t locator = 0, type = 0;
    const auto* methods = (const uint8_t*)(uintptr_t)table;
    if (!IsGameMemory(methods - 4, 4) || !ReadMemory(methods - 4, &locator)) return;
    const auto* record = (const uint8_t*)(uintptr_t)locator;
    if (!IsGameMemory(record, 16) || !ReadMemory(record + 12, &type)) return;
    const char* name = (const char*)(uintptr_t)type + 8;
    size_t n = 0;
    while (n + 1 < size && IsGameMemory(name + n, 1) && name[n]) out[n] = name[n], ++n;
    out[n] = 0;
    // ".?AVCPlayerPed@@" is "CPlayerPed"; ".?AVdatBase@rage@@" is "datBase@rage".
    if (!strncmp(out, ".?AV", 4) || !strncmp(out, ".?AU", 4)) memmove(out, out + 4, strlen(out + 4) + 1);
    const size_t length = strlen(out);
    if (length >= 2 && !strcmp(out + length - 2, "@@")) out[length - 2] = 0;
}

// The class of a method table, -1 when the table is no class of the game's (not in its image, or with no type record).
int KindOf(uint32_t table) {
    for (int i = 0; i < g_kindCount; ++i)
        if (g_kinds[i].table == table) return i;
    if (g_kindCount >= (int)(sizeof g_kinds / sizeof g_kinds[0])) return -1;
    Kind& kind = g_kinds[g_kindCount];
    ClassName(table, kind.name, sizeof kind.name);
    if (!kind.name[0]) return -1;
    kind.table = table;
    kind.destroyed = !strcmp(kind.name, "datBase@rage");
    kind.hangs = (strstr(kind.name, "Object") && !strstr(kind.name, "Dummy")) || strstr(kind.name, "Pickup") || strstr(kind.name, "Projectile");
    kind.body = !strcmp(kind.name, "CPed");
    kind.ped = strstr(kind.name, "Ped") != nullptr;
    kind.standIn = !strcmp(kind.name, "CDummyPed");
    return g_kindCount++;
}

// The class of the thing at `at` (-1: no class of the game's), and its method table.
int KindAt(uint32_t at, uint32_t* table) {
    *table = 0;
    return ReadMemory((const uint8_t*)(uintptr_t)at, table) ? KindOf(*table) : -1;
}

// What the watch knows of one thing in the list. Two tables: the last look's, and the one this look fills. (Made at the
// first look of a game that asks for the watch, so that no other game gives room to them.)
struct Thing {
    uint32_t at;          // its address (0: a free place in the table)
    int kind;             // its class (g_kinds) + 1 when it was last seen whole (0: never seen whole)
    unsigned long since;  // when it was first seen in the list
    unsigned long whole;  // when it was last seen whole
    int16_t model;
    uint32_t eventId;     // a body's event id
    float health;         // a body's health (0 or less: dead)
    uint32_t on;          // the thing it hangs on, when last seen whole
    int onKind;           // that thing's class + 1
    uint32_t word8, wordC;  // its words at +8 and +0xC when last seen whole (the crash records have them of the dead)
    bool unheld;          // a body that no event id leads to (UnheldBody)
};
const int kTableBits = 13, kTableSize = 1 << kTableBits;
Thing (*g_tables)[kTableSize] = nullptr;
int g_current = 0;  // the table of the last look

uint32_t Slot(uint32_t at) { return ((at >> 3) * 2654435761u) >> (32 - kTableBits); }

// The place of `at` in `table`, or the first free place on the way to it; -1 when the table is full.
int Probe(const Thing* table, uint32_t at) {
    for (uint32_t i = Slot(at), n = 0; n < (uint32_t)kTableSize; ++n, i = (i + 1) & (kTableSize - 1))
        if (table[i].at == at || !table[i].at) return (int)i;
    return -1;
}

const Thing* Find(const Thing* table, uint32_t at) {
    const int i = at ? Probe(table, at) : -1;
    return i >= 0 && table[i].at == at ? &table[i] : nullptr;
}

// The thing's place in `table`, made when it has none; `already` says it had one (it is in the list twice).
Thing* Put(Thing* table, uint32_t at, bool* already) {
    const int i = Probe(table, at);
    *already = i >= 0 && table[i].at == at;
    if (i < 0) return nullptr;
    table[i].at = at;
    return &table[i];
}

// Things hung on others in the last look, counted by both classes (a CObject on a CPed: a gun in a bot's hand).
struct Hung {
    int kind, on, count;
};
Hung g_hung[32];
int g_hungCount = 0;

void CountHung(int kind, int on) {
    for (int i = 0; i < g_hungCount; ++i)
        if (g_hung[i].kind == kind && g_hung[i].on == on) return (void)++g_hung[i].count;
    if (g_hungCount < (int)(sizeof g_hung / sizeof g_hung[0])) g_hung[g_hungCount++] = {kind, on, 1};
}

// Corpse stand-ins with a body behind them, in the last look: the stand-in and the body (checked after the look against
// the list: a body behind a stand-in that the list holds too is deleted twice when the game clears the match, once as
// itself and once by the stand-in's destructor, unless the stand-in comes after it).
struct Behind {
    uint32_t standIn, body;
};
Behind g_behind[64];
int g_behindCount = 0, g_standIns = 0;
int g_astrayLines = 0;    // lines about astray things in this match so far
int g_unheldBodies = 0;   // bodies nobody holds in the last look (UnheldBody)
int g_unheldLines = 0;    // lines about bodies nobody holds in this match so far
int g_deadBodies = 0;     // dead CPeds in the last look (a body that dies is normally taken out of the list soon after)
uint32_t g_levels = 0;    // the tree's number of levels below its first place, read at each look

// The crash records' destroyed things all began with the same kind of words: rage's datBase table, 0, at +8 one byte
// (3D, FF, 7F, 3F) and at +0xC 7FFFFFxx (F2, FE, DD, F1). A whole thing with those at +8 and +0xC is of a class the dead
// one may have been.
bool LikeCrash(uint32_t word8, uint32_t wordC) { return word8 <= 0xFF && (wordC & 0xFFFFFF00u) == 0x7FFFFF00u; }

// What the plugin did to things of the game (WorldWatchNote), the latest 128.
struct Note {
    uint32_t at = 0;
    unsigned long when = 0;
    char what[80] = "";
};
Note g_notes[128];
unsigned g_nextNote = 0;

const Note* LastNote(uint32_t at) {
    for (unsigned n = 1; n <= sizeof g_notes / sizeof g_notes[0] && n <= g_nextNote; ++n) {
        const Note& note = g_notes[(g_nextNote - n) % (sizeof g_notes / sizeof g_notes[0])];
        if (note.at == at) return &note;
    }
    return nullptr;
}

// Findings already reported, each once: a destroyed thing by its address, a thing listed twice by its address + 1, a body
// both behind a stand-in and in the list by its address + 2, a thing away from its handle's place by its address + 3
// (the game's things lie at addresses divisible by four).
uint32_t g_said[64];
unsigned g_saidCount = 0;
bool SaidBefore(uint32_t key) {
    for (unsigned i = 0; i < g_saidCount && i < sizeof g_said / sizeof g_said[0]; ++i)
        if (g_said[i] == key) return true;
    g_said[g_saidCount++ % (sizeof g_said / sizeof g_said[0])] = key;
    return false;
}

// Adds to the line being made in `out` (`*used` bytes of it so far); nothing once the line is full.
void Append(char* out, size_t size, size_t* used, const char* fmt, ...) __attribute__((format(printf, 4, 5)));
void Append(char* out, size_t size, size_t* used, const char* fmt, ...) {
    if (*used + 1 >= size) return;
    va_list args;
    va_start(args, fmt);
    const int wrote = vsnprintf(out + *used, size - *used, fmt, args);
    va_end(args);
    if (wrote > 0) *used = *used + (size_t)wrote < size ? *used + (size_t)wrote : size - 1;
}

// "a CPlayerPed (model 212, event id 3), in the list since 4200 ms ago, last seen whole 300 ms ago; the plugin, 350 ms
// ago: slot 2's body taken out (alive, the player leaves)"
void Describe(uint32_t at, const Thing* thing, unsigned long now, char* out, size_t size) {
    size_t used = 0;
    out[0] = 0;
    if (thing && thing->kind) {
        Append(out, size, &used, "a %s (model %d, event id %X, health %.0f, +8 %X, +0xC %X), in the list since %lu ms ago, last seen whole %lu ms ago",
               g_kinds[thing->kind - 1].name, (int)thing->model, (unsigned)thing->eventId, (double)thing->health, (unsigned)thing->word8,
               (unsigned)thing->wordC, now - thing->since, now - thing->whole);
        if (thing->onKind) Append(out, size, &used, ", hung on the %s at %08X", g_kinds[thing->onKind - 1].name, (unsigned)thing->on);
    } else if (thing) {
        Append(out, size, &used, "never seen whole by the watch, in the list since %lu ms ago", now - thing->since);
    } else {
        Append(out, size, &used, "not in the world's list at the watch's last look");
    }
    const Note* note = LastNote(at);
    Append(out, size, &used, "; the plugin, %lu ms before: %s", note ? now - note->when : 0, note ? note->what : "nothing noted");
}

// The thing's first words and the fields that say what it was.
void LogWords(const char* intro, uint32_t at) {
    const auto* thing = (const uint8_t*)(uintptr_t)at;
    char words[16 * 9];
    size_t used = 0;
    words[0] = 0;
    for (int i = 0; i < 16; ++i) {
        uint32_t word = 0;
        ReadMemory(thing + 4 * i, &word);
        Append(words, sizeof words, &used, "%s%08X", i ? " " : "", (unsigned)word);
    }
    uint32_t inTree = 0, eventId = 0, corpse = 0;
    int16_t model = 0;
    ReadMemory(thing + kThingModel, &model), ReadMemory(thing + kThingInTree, &inTree), ReadMemory(thing + kPedEventId, &eventId),
        ReadMemory(thing + kPedCorpseNumber, &corpse);
    Log("%s %08X: %s; model %d, place in the tree %08X, (as a body) event id %X, corpse number %X", intro, (unsigned)at, words, (int)model,
        (unsigned)inTree, (unsigned)eventId, (unsigned)corpse);
}

// The classes of the last look as "CObject 12, ...", or with `part` as "CObject 3 of 12, ..." for those whose part is
// not 0. Returns how much was written.
size_t ListKinds(char* out, size_t size, int Kind::*part) {
    size_t used = 0;
    out[0] = 0;
    for (int i = 0; i < g_kindCount; ++i) {
        const Kind& kind = g_kinds[i];
        if (!(part ? kind.*part : kind.count)) continue;
        if (part) Append(out, size, &used, "%s%s %d of %d", used ? ", " : "", kind.name, kind.*part, kind.count);
        else Append(out, size, &used, "%s%s %d", used ? ", " : "", kind.name, kind.count);
    }
    return used;
}

struct Look {
    int places = 0, things = 0, destroyed = 0, twice = 0, astray = 0;
    bool cut = false;
};

// A body nobody holds: a CPed in the world whose event id leads the game's own lookup to another body or to none, so
// that no command of the mode script or the plugin reaches it. (Seen 2026-12-05 in the lab: one such body in the list
// right after every bot body was gone, twice in nine take-outs, each when a bot's living body had been taken out.)
// Its first look logs what it is, with the plugin's last note about that address.
void LogUnheld(uint32_t at, const Thing* thing, unsigned long now) {
    const auto* p = (const uint8_t*)(uintptr_t)at;
    uint32_t corpse = 0, flags = 0, flags2 = 0, network = 0, ragdoll = 0, handle = 0;
    float health = 0;
    ReadMemory(p + kPedCorpseNumber, &corpse), ReadMemory(p + kPedFlags, &flags), ReadMemory(p + kThingFlags2, &flags2),
        ReadMemory(p + kPedNetwork, &network), ReadMemory(p + kPedRagdoll, &ragdoll), ReadMemory(p + kThingInTree, &handle),
        ReadMemory(p + kBodyHealth, &health);
    BodyPool pool;
    int place = -1;
    uint8_t mark = 0;
    if (BridgeBodyPool(&pool) && at >= pool.bodies && (at - pool.bodies) % pool.each == 0 && (at - pool.bodies) / pool.each < (uint32_t)pool.size) {
        place = (int)((at - pool.bodies) / pool.each);
        ReadMemory((const uint8_t*)(uintptr_t)(pool.marks + (uint32_t)place), &mark);
    }
    const uint8_t* led = BridgeBodyOfEventId(thing->eventId);
    char lead[48], what[320];
    if (!thing->eventId) snprintf(lead, sizeof lead, "none");
    else if (led) snprintf(lead, sizeof lead, "%X, which leads to the body at %08X", (unsigned)thing->eventId, (unsigned)(uintptr_t)led);
    else snprintf(lead, sizeof lead, "%X, which leads to no body", (unsigned)thing->eventId);
    Describe(at, thing, now, what, sizeof what);
    Log("world watch: a body nobody holds is in the world's list at %08X (place %d of the game's pool of bodies, mark %02X): event id %s; corpse number %X, "
        "health %.1f, flags %08X %08X, network part %08X, ragdoll piece %08X, handle %08X; %s",
        (unsigned)at, place, (unsigned)mark, lead, (unsigned)corpse, (double)health, (unsigned)flags, (unsigned)flags2, (unsigned)network, (unsigned)ragdoll,
        (unsigned)handle, what);
}

// Whether a CPed of this look is a body nobody holds, kept for the next look; its first look as one is logged. A CPed
// that neither an event id nor a corpse number names was never a fighter: the menus' own figure is one, in the world's
// list in the menus and for a moment after a match starts (seen in every lab game of 2026-12-05), while a corpse copy
// keeps the corpse number of the body it copies.
void UnheldBody(uint32_t at, Thing* thing, unsigned long now) {
    const bool was = thing->unheld;
    uint32_t corpse = 0;
    const bool fighter = thing->eventId || (ReadMemory((const uint8_t*)(uintptr_t)at + kPedCorpseNumber, &corpse) && corpse);
    thing->unheld = fighter && BridgeBodyOfEventId(thing->eventId) != (const uint8_t*)(uintptr_t)at;
    if (!thing->unheld) return;
    ++g_unheldBodies;
    if (!was && g_unheldLines < kMostUnheldLines) {
        ++g_unheldLines;
        LogUnheld(at, thing, now);
    }
}

// The bodies nobody held at the last look that this look did not find so: gone from the list (the game took them out
// of the world, and then deleted them or not yet), or held again.
void UnheldGone(const Thing* last, const Thing* fresh, unsigned long now) {
    for (int i = 0; i < kTableSize && g_unheldLines < kMostUnheldLines; ++i) {
        const uint32_t at = last[i].at;
        if (!at || !last[i].unheld) continue;
        const Thing* still = Find(fresh, at);
        if (still && still->unheld) continue;
        ++g_unheldLines;
        if (still) {
            Log("world watch: the body at %08X is held again (event id %X)", (unsigned)at, (unsigned)still->eventId);
            continue;
        }
        uint32_t table = 0;
        const int kind = KindAt(at, &table);
        Log("world watch: the body nobody held at %08X left the world's list after %lu ms; it is %s", (unsigned)at, now - last[i].since,
            kind < 0                  ? "no thing of the game now"
            : g_kinds[kind].destroyed ? "destroyed now (deleted, its entry gone with it)"
            : g_kinds[kind].body      ? "whole still (out of the world, not deleted yet)"
                                      : "of another class now (its memory used again)");
    }
}

// The place the game's own lookup finds from a thing's handle, without making any place on the way as the game may:
// null when the handle says "out of the tree" or leads nowhere.
const uint8_t* PlaceOfHandle(const uint8_t* first, uint32_t handle) {
    if (handle == kOutOfTree || g_levels > 16) return nullptr;
    const uint32_t down = handle & 0xF, way = handle >> 12;
    const uint8_t* place = first;
    for (uint32_t i = 0; i < down && place; ++i) {
        const int shift = 2 * ((int)g_levels - 1 - (int)i);
        uint32_t inner = 0;
        if (shift < 0 || !ReadMemory(place + kPlaceInner + 4 * ((way >> shift) & 3), &inner)) return nullptr;
        place = (const uint8_t*)(uintptr_t)inner;
    }
    return place;
}

// A whole thing: what it is, its words at +8 and +0xC, and what it hangs on. The first of each class in a match has its
// words logged, to set beside the crash records' dead thing.
void Seen(uint32_t at, int kind, Thing* thing, unsigned long now) {
    Kind& of = g_kinds[kind];
    const auto* p = (const uint8_t*)(uintptr_t)at;
    thing->kind = kind + 1, thing->whole = now;
    ReadMemory(p + kThingModel, &thing->model);
    if (of.ped) ReadMemory(p + kPedEventId, &thing->eventId), ReadMemory(p + kBodyHealth, &thing->health);
    ++of.count;
    if (of.body && thing->health <= 0) ++g_deadBodies;
    if (of.body) UnheldBody(at, thing, now);
    uint32_t words[4] = {};
    if (ReadMemory(p, &words)) {
        thing->word8 = words[2], thing->wordC = words[3];
        if (LikeCrash(words[2], words[3])) ++of.likeCrash;
    }
    if (!of.shown) {
        of.shown = true;
        char intro[80];
        snprintf(intro, sizeof intro, "world watch: the match's first %s, at", of.name);
        LogWords(intro, at);
    }
    if (of.standIn) {
        ++g_standIns;
        uint32_t body = 0;
        if (ReadMemory(p + kStandInBody, &body) && body && g_behindCount < (int)(sizeof g_behind / sizeof g_behind[0]))
            g_behind[g_behindCount++] = {at, body};
    }
    thing->on = 0, thing->onKind = 0;
    uint8_t hangs = 0;
    uint32_t on = 0, onTable = 0;
    if (!of.hangs || !ReadMemory(p + kThingHangs, &hangs) || (hangs & 0xF) < 2 || !ReadMemory(p + kThingHangsOn, &on) || !on ||
        !ReadMemory((const uint8_t*)(uintptr_t)on, &onTable))
        return;
    const int onKind = KindOf(onTable);
    if (onKind < 0) return;
    thing->on = on, thing->onKind = onKind + 1;
    CountHung(kind, onKind);
}

// One thing of the list, met at `place` of it. Besides what Seen() keeps, it checks that the thing's handle leads to that
// place: the game's "take a thing out" looks for it only there, so a thing whose handle leads elsewhere would stay in the
// list when the game takes it out of the world and deletes it, and the match's clear would then run into it.
void See(uint32_t at, const uint8_t* first, const uint8_t* place, const Thing* last, Thing* fresh, unsigned long now, Look& look) {
    bool already = false;
    Thing* thing = Put(fresh, at, &already);
    const Thing* before = Find(last, at);
    uint32_t table = 0;
    const int kind = KindAt(at, &table);
    const bool destroyed = kind < 0 || g_kinds[kind].destroyed;
    if (thing && !already) {
        if (before) *thing = *before;
        else thing->since = now;
        if (!destroyed) Seen(at, kind, thing, now);
    }
    char what[320];
    uint32_t handle = 0;
    if (!destroyed && ReadMemory((const uint8_t*)(uintptr_t)at + kThingInTree, &handle) && PlaceOfHandle(first, handle) != place) {
        ++look.astray, ++g_kinds[kind].astray;
        if (g_astrayLines < kMostAstrayLines && !SaidBefore(at + 3)) {
            ++g_astrayLines;
            Describe(at, thing, now, what, sizeof what);
            Log("world watch: the thing at %08X sits at the list's place %08X, but its handle %08X %s: the game's \"take out\" would miss it: %s",
                (unsigned)at, (unsigned)(uintptr_t)place, (unsigned)handle, handle == kOutOfTree ? "says it is out of the list" : "leads elsewhere",
                what);
        }
    }
    if (already) {
        ++look.twice;
        if (!SaidBefore(at + 1)) {
            Describe(at, before, now, what, sizeof what);
            Log("world watch: the world's list holds the thing at %08X twice: %s", (unsigned)at, what);
        }
    }
    if (!destroyed) return;
    ++look.destroyed;
    if (SaidBefore(at)) return;
    Describe(at, before ? before : thing, now, what, sizeof what);
    Log("world watch: a DESTROYED thing is in the world's list at %08X (method table %08X, %s): it was %s", (unsigned)at, (unsigned)table,
        kind < 0 ? "no class of the game" : g_kinds[kind].name, what);
    LogWords("world watch: its words at", at);
}

const uint8_t* TreeFirstPlace() {
    const uint8_t* add = CheckedCode(kTreeAdd, kTreeAddBytes);
    uint32_t holder = 0, first = 0;
    if (!add || !ReadMemory(add + 6, &holder) || !ReadMemory((const uint8_t*)(uintptr_t)holder, &first)) return nullptr;
    return (const uint8_t*)(uintptr_t)first;
}

Look Walk(const uint8_t* first, unsigned long now) {
    Look look;
    const Thing* last = g_tables[g_current];
    Thing* fresh = g_tables[1 - g_current];
    memset(fresh, 0, sizeof g_tables[0]);
    for (int i = 0; i < g_kindCount; ++i) g_kinds[i].count = 0, g_kinds[i].likeCrash = 0, g_kinds[i].astray = 0;
    g_hungCount = 0, g_behindCount = 0, g_standIns = 0, g_unheldBodies = 0, g_deadBodies = 0;
    if (!ReadMemory(first + kTreeLevels, &g_levels)) g_levels = kOutOfTree;  // (then no handle leads anywhere)
    static const uint8_t* places[kMostPlaces];
    int waiting = 0;
    places[waiting++] = first;
    while (waiting > 0 && !look.cut) {
        const uint8_t* place = places[--waiting];
        ++look.places;
        uint32_t holder = 0, count = 0, entries = 0;
        if (ReadMemory(place + kPlaceEntries, &holder) && holder && ReadMemory((const uint8_t*)(uintptr_t)holder + kEntriesCount, &count) &&
            ReadMemory((const uint8_t*)(uintptr_t)holder + kEntriesAt, &entries) && entries) {
            for (uint32_t i = 0; i < count && !look.cut; ++i) {
                uint32_t at = 0;
                if (!ReadMemory((const uint8_t*)(uintptr_t)(entries + i * kEntryBytes + kEntryThing), &at) || !at) continue;
                look.cut = ++look.things > kMostThings;
                if (!look.cut) See(at, first, place, last, fresh, now, look);
            }
        }
        for (int c = 0; c < 4; ++c) {
            uint32_t inner = 0;
            if (!ReadMemory(place + kPlaceInner + 4 * c, &inner) || !inner) continue;
            look.cut = look.cut || look.places + waiting >= kMostPlaces;
            if (!look.cut) places[waiting++] = (const uint8_t*)(uintptr_t)inner;
        }
    }
    UnheldGone(last, fresh, now);
    g_current = 1 - g_current;
    return look;
}

// The bodies behind corpse stand-ins that the list holds as well (each such pair is logged once, with what the watch
// and the plugin know of the body). Returns how many.
int CheckBehind(unsigned long now) {
    int both = 0;
    for (int i = 0; i < g_behindCount; ++i) {
        const Thing* body = Find(g_tables[g_current], g_behind[i].body);
        if (!body) continue;
        ++both;
        if (SaidBefore(g_behind[i].body + 2)) continue;
        uint32_t standInId = 0;
        ReadMemory((const uint8_t*)(uintptr_t)g_behind[i].standIn + kStandInEventId, &standInId);
        char what[320];
        Describe(g_behind[i].body, body, now, what, sizeof what);
        Log("world watch: the corpse stand-in at %08X (event id %X) keeps the body at %08X behind it, and the list holds that body too: %s",
            (unsigned)g_behind[i].standIn, (unsigned)standInId, (unsigned)g_behind[i].body, what);
        LogWords("world watch: that body's words at", g_behind[i].body);
    }
    return both;
}

// "hung on others: CObject on CPed 6, ..." and "like the crash records' dead thing: CObject 12, ...", after a summary.
void LogHungAndLikeCrash() {
    char hung[700], like[400];
    size_t used = 0;
    hung[0] = 0;
    for (int i = 0; i < g_hungCount; ++i)
        Append(hung, sizeof hung, &used, "%s%s on %s %d", used ? ", " : "", g_kinds[g_hung[i].kind].name, g_kinds[g_hung[i].on].name, g_hung[i].count);
    const size_t likeUsed = ListKinds(like, sizeof like, &Kind::likeCrash);
    Log("world watch: hung on others: %s; starting like the crash records' dead thing (+8 one byte, +0xC 7FFFFFxx): %s", used ? hung : "none",
        likeUsed ? like : "none");
}

unsigned long g_lastLook = 0, g_lastSummary = 0;
const uint8_t* g_lastFirst = nullptr;

void LookNow(const char* moment, unsigned long now) {
    g_lastLook = now;
    if (!g_tables && !(g_tables = (Thing(*)[kTableSize])calloc(2, sizeof g_tables[0]))) return;
    const uint8_t* first = TreeFirstPlace();
    if (first != g_lastFirst) {
        Log("world watch: the world's list %s", first ? "is there: the watch looks through it four times a second" : "is gone (no match)");
        g_lastFirst = first;
        g_lastSummary = 0;
        for (int i = 0; i < g_kindCount; ++i) g_kinds[i].shown = false;
        g_astrayLines = g_unheldLines = 0;
        for (int i = 0; i < kTableSize; ++i) g_tables[g_current][i].unheld = false;  // (the old list's bodies are not reported as gone)
    }
    if (!first) return;
    const Look look = Walk(first, now);
    const int bothListed = CheckBehind(now);
    // (A line at a named moment, at the first look, once a minute, and whenever what is wrong in the list changes.)
    static Look said;
    static int saidBoth = 0;
    const bool news = look.destroyed != said.destroyed || look.twice != said.twice || look.astray != said.astray || look.cut != said.cut ||
                      bothListed != saidBoth;
    said = look, saidBoth = bothListed;
    if (!moment && !news && g_lastSummary && now - g_lastSummary < kSummaryEveryMs) return;
    g_lastSummary = now;
    char kinds[600];
    const size_t used = ListKinds(kinds, sizeof kinds, nullptr);
    Log("world watch%s%s%s: %d things in %d places of the world's list (%s); %d destroyed, %d listed twice, %d away from their handle's place, %d "
        "bodies nobody holds, %d dead bodies%s",
        moment ? " (" : "", moment ? moment : "", moment ? ")" : "", look.things, look.places, used ? kinds : "none", look.destroyed, look.twice,
        look.astray, g_unheldBodies, g_deadBodies, look.cut ? "; more than the watch reads, cut short" : "");
    if (look.astray) {
        ListKinds(kinds, sizeof kinds, &Kind::astray);
        Log("world watch: away from their handle's place: %s", kinds);
    }
    LogHungAndLikeCrash();
    Log("world watch: corpse stand-ins %d, with a body behind them %d, whose body the list holds too %d", g_standIns, g_behindCount, bothListed);
}

PVOID g_faultHandler = nullptr;

const Thing* Watched(uint32_t at) { return g_tables ? Find(g_tables[g_current], at) : nullptr; }

void FaultDescribe(const char* which, uint32_t at) {
    const unsigned long now = GetTickCount();
    const Thing* thing = Watched(at);
    if (!thing && !LastNote(at)) {
        Log("FAULT world watch: %s %08X is no thing the watch saw in the world's list", which, (unsigned)at);
        return;
    }
    char what[320];
    Describe(at, thing, now, what, sizeof what);
    Log("FAULT world watch: %s %08X was %s", which, (unsigned)at, what);
    LogWords("FAULT world watch: the words at", at);
}

// A node of the match's clearing list: true when it holds a thing and its next node is the one 8 bytes below it.
bool ClearingNode(uint32_t node, uint32_t* thing) {
    uint32_t next = 0;
    return ReadMemory((const uint8_t*)(uintptr_t)node, thing) && ReadMemory((const uint8_t*)(uintptr_t)(node + 4), &next) && next == node - 8;
}

// The game clears a match (exe+714FD0) from a list it first copies out of the tree: nodes of 8 bytes {thing, next},
// handed out one after another and gone through from the last one made, so each node lies 8 bytes below the one before
// it. When the clearing faults on a thing, edi holds the next node and the faulting thing's own node is the one above;
// the nodes above that one are the things the clearing deleted just before.
void FaultClearingOrder(uint32_t at, uint32_t edi) {
    const uint32_t node = edi + 8;
    uint32_t thing = 0;
    if (!ClearingNode(node, &thing) || thing != at) {
        Log("FAULT world watch: not in the match's clearing list (edi %08X)", (unsigned)edi);
        return;
    }
    const unsigned long now = GetTickCount();
    for (int n = 1; n <= 6; ++n) {
        uint32_t beforeThing = 0;
        if (!ClearingNode(node + 8 * n, &beforeThing)) break;
        char what[320];
        Describe(beforeThing, Watched(beforeThing), now, what, sizeof what);
        Log("FAULT world watch: deleted %d before it in the match's clearing: the thing at %08X, %s", n, (unsigned)beforeThing, what);
    }
}

LONG CALLBACK OnFault(EXCEPTION_POINTERS* info) {
    static LONG reports = 0;
    const EXCEPTION_RECORD* record = info->ExceptionRecord;
    if (record->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || InterlockedIncrement(&reports) > 2) return EXCEPTION_CONTINUE_SEARCH;
    const auto at = (uint32_t)(uintptr_t)record->ExceptionAddress;
    const auto touched = record->NumberParameters >= 2 ? (uint32_t)record->ExceptionInformation[1] : 0u;
    FaultDescribe("the fault address", at);
    if (touched && touched != at) FaultDescribe("the address it touched", touched);
    FaultClearingOrder(at, (uint32_t)info->ContextRecord->Edi);
    return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

bool WorldWatchOn() { return Enabled(); }

const char* GameClassOf(uint32_t table, bool* destroyed) {
    const int kind = KindOf(table);
    *destroyed = kind >= 0 && g_kinds[kind].destroyed;
    return kind >= 0 ? g_kinds[kind].name : nullptr;
}

void WorldWatchStep(unsigned long now) {
    if (now - g_lastLook < kLookEveryMs || !Enabled()) return;
    LookNow(nullptr, now);
}

void WorldWatchLook(const char* moment) {
    if (Enabled()) LookNow(moment, GetTickCount());
}

void WorldWatchNote(const void* thing, const char* fmt, ...) {
    if (!thing || !Enabled()) return;
    Note& note = g_notes[g_nextNote++ % (sizeof g_notes / sizeof g_notes[0])];
    note.at = (uint32_t)(uintptr_t)thing;
    note.when = GetTickCount();
    va_list args;
    va_start(args, fmt);
    vsnprintf(note.what, sizeof note.what, fmt, args);
    va_end(args);
}

void WorldWatchFaultOn(bool on) {
    if (on && !g_faultHandler && Enabled()) {
        g_faultHandler = AddVectoredExceptionHandler(0, OnFault);
        Log("world watch: on (lab word worldwatch): the world's list is looked through four times a second, and a fault says what the watch knew");
    } else if (!on && g_faultHandler) {
        RemoveVectoredExceptionHandler(g_faultHandler);
        g_faultHandler = nullptr;
    }
}

}  // namespace kex
