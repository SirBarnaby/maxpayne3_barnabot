#include "looks.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>

#include "bridge.h"
#include "command.h"
#include "gamecode.h"
#include "gamedata.h"
#include "log.h"
#include "perf.h"

namespace kex {

namespace {

// Researched build: where things are in the game's program file (the address in the file minus its base).
// The avatar manager is one fixed object, made the first time the game asks for it (bit 0 of the "made" word).
const uint32_t kManagerAt = 0x15C6638, kManagerMadeAt = 0x15C6770;
// The avatar slots: a pointer to records of kSlotBytes with the slot's hash, and their count (16 bits).
const uint32_t kSlotsAt = 0x1922120, kSlotCountAt = 0x1922124;
const int kSlotBytes = 0x48, kSlotHash = 0x44;
// The model infos: one pointer per model number.
const uint32_t kModelInfosAt = 0x13ECC90;
const int kPedModelNumber = 0x66, kModelInfoHash = 0x3C, kModelInfoLoaded = 0x9D;
// Manager: outfits that are saved or loaded (entries), per slot the two avatar records and the chosen sex, all
// records, and the avatars a script asked to have loaded.
const int kMgrEntries = 0x10, kMgrEntryCount = 0x14, kMgrSlots = 0x40, kMgrSlotCount = 0x44, kMgrRecords = 0x48, kMgrRecordCount = 0x4C,
          kMgrPreloaded = 0x58, kMgrPreloadCount = 0x98;
const int kEntryBytes = 0x24, kEntrySlotHash = 0, kEntrySex = 8;
const int kPerSlotBytes = 16, kChosenSex = 0xC;
const int kRecordModel = 0x28, kRecordFixed = 0x150, kRecordPayneKiller = 0x151;
const int kMostPreloaded = 16, kMostSlots = 128;
// Choosing a look for a bot: the step through the lists, where the characters start, and the places in the game's
// list of avatars to load that are left to the game (Payne Killer loads its two characters).
const int kLookStep = 7, kLookStart = 3, kPreloadsLeftFree = 3;

const uint32_t kNetworkPreloadAvatar = 0x38209242, kSelectedDeathmatchSlot = 0x51611F4D, kGetPedModel = 0x25F5E8E1, kHasModelLoaded = 0x62BFDB37;
// The manager's "load this avatar record" and "put the outfit of this slot on this fighter", checked by their bytes.
const uint32_t kPreloadRecord = 0x222130, kDressPed = 0x224450;
const char kPreloadRecordBytes[] = "56 57 8B 7C 24 0C 8B F1 85 FF 74 4F 8B 8E 98 00 00 00 33 C0 85 C9 7E 0B 39 7C 86 58";
const char kDressPedBytes[] = "55 8B EC 83 E4 F0 81 EC 64 01 00 00 53 56 57 8B F1 E8 7A FE FF FF 8B 45 08 85 C0 75";
#if defined(_WIN32) && !defined(_WIN64)
using PreloadRecordFn = bool (__thiscall*)(void* manager, const void* record);
using DressPedFn = void (__thiscall*)(void* manager, void* ped, int slotIndex, int extraA, int extraB);
#else
using PreloadRecordFn = bool (*)(void*, const void*);
using DressPedFn = void (*)(void*, void*, int, int, int);
#endif

const unsigned long kLogEveryMs = 1000;
const int kLogTimes = 12;
const uint32_t kBotSlots = 16;

struct Look {
    uint32_t slotHash = 0, model = 0;
    int slotIndex = -1, sex = 0;
    const uint8_t* record = nullptr;
    bool watched = false;  // lab: its loading is logged for a while
    bool leftOffTold = false;  // "the outfit is left off" has been logged
    int logged = 0;
    unsigned long lastLog = 0;
};
Look g_looks[kBotSlots];

const uint8_t* Image() {
    return (const uint8_t*)GetModuleHandleW(nullptr);
}

template <typename T>
T At(const uint8_t* at, T otherwise = T{}) {
    T value = otherwise;
    ReadMemory(at, &value);
    return value;
}

const uint8_t* PointerAt(const uint8_t* at) {
    return (const uint8_t*)(uintptr_t)At<uint32_t>(at);
}

uint8_t* Manager() {
    const uint8_t* image = Image();
    return At<uint32_t>(image + kManagerMadeAt) & 1 ? const_cast<uint8_t*>(image) + kManagerAt : nullptr;
}

int SlotCount() {
    const int count = At<uint16_t>(Image() + kSlotCountAt);
    return count <= kMostSlots ? count : 0;
}

uint32_t SlotHash(int index) {
    const uint8_t* slots = PointerAt(Image() + kSlotsAt);
    return slots && index >= 0 && index < SlotCount() ? At<uint32_t>(slots + index * kSlotBytes + kSlotHash) : 0;
}

int SlotIndex(uint32_t hash) {
    for (int i = 0, count = SlotCount(); hash && i < count; ++i) {
        if (SlotHash(i) == hash) return i;
    }
    return -1;
}

// The sex chosen in the menus for a slot (0 or 1), and the slot's avatar record for a sex.
int ChosenSex(const uint8_t* manager, int index) {
    const uint8_t* perSlot = PointerAt(manager + kMgrSlots);
    const int sex = perSlot ? At<int32_t>(perSlot + index * kPerSlotBytes + kChosenSex) : 0;
    return sex == 1 ? 1 : 0;
}

const uint8_t* Record(const uint8_t* manager, int index, int sex) {
    const uint8_t* perSlot = PointerAt(manager + kMgrSlots);
    if (!perSlot || index < 0 || index >= At<uint16_t>(manager + kMgrSlotCount) || sex < 0 || sex > 1) return nullptr;
    const uint8_t* record = PointerAt(perSlot + index * kPerSlotBytes + sex * 4);
    return record && IsReadableMemory(record, kRecordPayneKiller + 1) ? record : nullptr;
}

bool Preloaded(const uint8_t* manager, const uint8_t* record) {
    const int count = At<int32_t>(manager + kMgrPreloadCount);
    for (int i = 0; i < count && i < kMostPreloaded; ++i) {
        if (PointerAt(manager + kMgrPreloaded + i * 4) == record) return true;
    }
    return false;
}

// The record of the avatar whose body has this model hash, as the game's own "dress" looks it up.
const uint8_t* RecordOfModel(const uint8_t* manager, uint32_t model) {
    const uint8_t* records = PointerAt(manager + kMgrRecords);
    const int count = At<uint16_t>(manager + kMgrRecordCount);
    for (int i = 0; records && i < count; ++i) {
        const uint8_t* record = PointerAt(records + i * 4);
        if (record && At<uint32_t>(record + kRecordModel) == model) return record;
    }
    return nullptr;
}

bool HasEntry(const uint8_t* manager, uint32_t slotHash, int sex) {
    const uint8_t* entries = PointerAt(manager + kMgrEntries);
    const int count = At<uint16_t>(manager + kMgrEntryCount);
    for (int i = 0; entries && i < count; ++i) {
        const uint8_t* entry = entries + i * kEntryBytes;
        if (At<uint32_t>(entry + kEntrySlotHash) == slotHash && At<int32_t>(entry + kEntrySex, -1) == sex) return true;
    }
    return false;
}

}  // namespace

void LooksLog() {
    const uint8_t* manager = Manager();
    if (!manager) {
        Log("looks: the game has not made its avatar manager yet");
        return;
    }
    const int count = SlotCount();
    Log("looks: %d avatar slot(s) (the manager knows %u); %u record(s), %u outfit entr(ies), %d asked to be loaded", count,
        (unsigned)At<uint16_t>(manager + kMgrSlotCount), (unsigned)At<uint16_t>(manager + kMgrRecordCount), (unsigned)At<uint16_t>(manager + kMgrEntryCount),
        (int)At<int32_t>(manager + kMgrPreloadCount));
    for (int i = 0; i < count; ++i) {
        char text[200] = "";
        int at = 0;
        for (int sex = 0; sex < 2; ++sex) {
            const uint8_t* record = Record(manager, i, sex);
            if (!record) {
                at += snprintf(text + at, sizeof text - at, " | sex %d: none", sex);
                continue;
            }
            at += snprintf(text + at, sizeof text - at, " | sex %d: body 0x%08X fixed %u payne-killer %u%s%s", sex, (unsigned)At<uint32_t>(record + kRecordModel),
                           (unsigned)At<uint8_t>(record + kRecordFixed), (unsigned)At<uint8_t>(record + kRecordPayneKiller),
                           Preloaded(manager, record) ? " asked-for" : "", HasEntry(manager, SlotHash(i), sex) ? " has-entry" : "");
        }
        Log("looks: slot %d hash 0x%08X chosen sex %d%s", i, (unsigned)SlotHash(i), ChosenSex(manager, i), text);
    }
}

bool LookAsk(void* thread, uint32_t botSlot, uint32_t slotHash, int sex) {
    uint8_t* manager = Manager();
    const int index = SlotIndex(slotHash);
    if (!manager || index < 0 || botSlot >= kBotSlots) {
        Log("looks: no avatar slot with hash 0x%08X", (unsigned)slotHash);
        return false;
    }
    const int chosen = ChosenSex(manager, index);
    if (sex < 0) sex = chosen;
    const uint8_t* record = Record(manager, index, sex);
    if (!record) {
        Log("looks: avatar slot %d has no record for sex %d", index, sex);
        return false;
    }
    Look& look = g_looks[botSlot];
    look = Look{};
    look.slotHash = slotHash;
    look.slotIndex = index;
    look.sex = sex;
    look.record = record;
    look.model = At<uint32_t>(record + kRecordModel);
    look.watched = true;
    const char* how = "it was asked for already";
    if (!Preloaded(manager, record)) {
        if (At<int32_t>(manager + kMgrPreloadCount) >= kMostPreloaded) {
            how = "the game's list of avatars to load is full";
        } else if (sex == chosen) {
            Call(thread, kNetworkPreloadAvatar, slotHash);  // the script command loads the chosen sex
            how = "asked the game to load it (script command)";
        } else if (const uint8_t* preload = CheckedCode(kPreloadRecord, kPreloadRecordBytes)) {
            ((PreloadRecordFn)preload)(manager, record);
            how = "asked the game to load it (its own function)";
        } else {
            how = "the game's load function does not look as researched, not asked";
        }
    }
    Log("looks: bot slot %u wants avatar slot %d (hash 0x%08X, sex %d): body 0x%08X; %s", (unsigned)botSlot, index, (unsigned)slotHash, sex,
        (unsigned)look.model, how);
    return true;
}

// Payne Killer: the avatar slot of the human's own body when it is a gang fighter's (not a fixed-outfit character's),
// else -1. The others of Payne Killer are one side, and the human's look is the side's look on that map.
int GangSlotOfModel(const uint8_t* manager, uint32_t model) {
    const uint8_t* record = model ? RecordOfModel(manager, model) : nullptr;
    if (!record || At<uint8_t>(record + kRecordFixed) || At<uint8_t>(record + kRecordPayneKiller)) return -1;
    for (int i = 0, count = SlotCount(); i < count; ++i) {
        if (Record(manager, i, 0) == record || Record(manager, i, 1) == record) return i;
    }
    return -1;
}

uint32_t LookForBot(void* thread, uint32_t botSlot, int number, LookSide side, uint32_t humanModel) {
    const uint8_t* manager = Manager();
    if (!manager || botSlot >= kBotSlots || number < 0) return 0;
    if (side == LookSide::HumansSide) {
        // Payne Killer's others: the human's own gang on this map, men and women in turn (owner 2026-12-05: team mates
        // wore story characters such as Nicole Horne instead of the map's side).
        const int gang = GangSlotOfModel(manager, humanModel);
        if (gang >= 0) {
            // (Only a sex the game can dress: a fixed outfit or one saved for it, else the body comes bare.)
            auto dressable = [&](int one) {
                const uint8_t* record = Record(manager, gang, one);
                return record && (At<uint8_t>(record + kRecordFixed) || HasEntry(manager, SlotHash(gang), one));
            };
            int sex = number % 2;
            if (!dressable(sex)) sex = 1 - sex;
            if (dressable(sex) && LookAsk(thread, botSlot, SlotHash(gang), sex)) {
                g_looks[botSlot].watched = false;
                return g_looks[botSlot].model;
            }
        }
    }
    // What there is to wear: the gangs' fighters (men and women) and the game's characters with a fixed outfit.
    // Payne Killer's own characters stay with that mode.
    struct Choice {
        int index, sex;
    };
    static Choice gangs[kMostSlots * 2], people[kMostSlots * 2];
    int gangCount = 0, peopleCount = 0;
    const int own = SlotIndex((uint32_t)Call(thread, kSelectedDeathmatchSlot).Int());
    const uint8_t* ownRecord = own >= 0 ? Record(manager, own, ChosenSex(manager, own)) : nullptr;
    const uint32_t notModel = ownRecord ? At<uint32_t>(ownRecord + kRecordModel) : 0;
    for (int i = 0, count = SlotCount(); i < count; ++i) {
        for (int sex = 0; sex < 2; ++sex) {
            const uint8_t* record = Record(manager, i, sex);
            const uint32_t model = record ? At<uint32_t>(record + kRecordModel) : 0;
            if (!model || model == notModel || At<uint8_t>(record + kRecordPayneKiller)) continue;
            if (At<uint8_t>(record + kRecordFixed)) people[peopleCount++] = {i, sex};
            else if (HasEntry(manager, SlotHash(i), sex)) gangs[gangCount++] = {i, sex};
        }
    }
    // Bots take turns: three gang fighters, then a character, and so on, each list walked in steps that spread the
    // looks. The characters are the game's own (Max, Passos and the story's people, the classic ones such as Nicole
    // Horne from the game's Classic Multiplayer Character Pack): one bot in four wears one, so a match looks like the gangs' fight it is
    // (owner 2026-12-05: half the bots were story people he did not know). On the human's side of Payne Killer (the
    // human's look not known yet): gang fighters only.
    const bool gang = peopleCount == 0 || (gangCount > 0 && (number % 4 != 3 || side == LookSide::HumansSide));
    const Choice* list = gang ? gangs : people;
    const int count = gang ? gangCount : peopleCount;
    if (count == 0) return 0;
    int step = kLookStep;
    while (count % step == 0) ++step;
    const int turn = gang ? number - number / 4 : number / 4;  // this bot's place among those of its list
    int at = (turn * step + (gang ? 0 : kLookStart)) % count;
    // The game loads a few avatars at a time: when its list is nearly full, a look that is in it already.
    const bool full = At<int32_t>(manager + kMgrPreloadCount) >= kMostPreloaded - kPreloadsLeftFree;
    for (int tried = 0; full && tried < count && !Preloaded(manager, Record(manager, list[at].index, list[at].sex)); ++tried) at = (at + 1) % count;
    if (full && !Preloaded(manager, Record(manager, list[at].index, list[at].sex))) {
        Log("looks: the game's list of avatars to load is full; bot slot %u keeps the usual body", (unsigned)botSlot);
        return 0;
    }
    if (!LookAsk(thread, botSlot, SlotHash(list[at].index), list[at].sex)) return 0;
    g_looks[botSlot].watched = false;
    return g_looks[botSlot].model;
}

uint32_t LookHero(void* thread, uint32_t botSlot, uint32_t slotHash, bool* ready) {
    *ready = false;
    uint8_t* manager = Manager();
    const int index = SlotIndex(slotHash);
    if (!manager || index < 0 || botSlot >= kBotSlots) return 0;
    Look& look = g_looks[botSlot];
    if (look.slotHash != slotHash || !look.record) {
        // The sex chosen in the menus first; a hero that has only the other one is asked for in that.
        const int chosen = ChosenSex(manager, index);
        const int sex = Record(manager, index, chosen) ? chosen : Record(manager, index, 1 - chosen) ? 1 - chosen : -2;
        if (sex < 0 || !LookAsk(thread, botSlot, slotHash, sex)) return 0;
        look.watched = false;
    }
    *ready = look.record && Preloaded(manager, look.record);
    return look.model;
}

void LookGo(uint32_t botSlot) {
    if (botSlot >= kBotSlots || !g_looks[botSlot].model) {
        Log("looks: no look was asked for bot slot %u", (unsigned)botSlot);
        return;
    }
    BridgeSetBody(botSlot, g_looks[botSlot].model);
    Log("looks: bot slot %u's next body is 0x%08X", (unsigned)botSlot, (unsigned)g_looks[botSlot].model);
}

void LooksOnNewBody(void* thread, uint32_t botSlot, uint32_t handle) {
    if (botSlot >= kBotSlots || !g_looks[botSlot].model) return;
    Look& look = g_looks[botSlot];
    const uint32_t model = (uint32_t)Call(thread, kGetPedModel, handle).Int();
    if (model != look.model) return;
    // The game's "dress" reports a problem through code this plugin never runs on purpose, so everything it checks
    // is checked here first: the fighter, its model info, and an outfit to put on (the avatar's fixed one, or the
    // one saved for the slot and the sex chosen in the menus).
    uint8_t* manager = Manager();
    uint8_t* ped = BridgeBody(botSlot);
    const uint8_t* dress = CheckedCode(kDressPed, kDressPedBytes);
    const int number = ped ? At<int16_t>(ped + kPedModelNumber, -1) : -1;
    const uint8_t* info = number >= 0 ? PointerAt(Image() + kModelInfosAt + number * 4) : nullptr;
    const bool infoGood = info && At<uint8_t>(info + kModelInfoLoaded) && At<uint32_t>(info + kModelInfoHash) == model;
    const uint8_t* record = manager && infoGood ? RecordOfModel(manager, model) : nullptr;
    const bool fixed = record && At<uint8_t>(record + kRecordFixed);
    const bool saved = manager && infoGood && look.sex == ChosenSex(manager, look.slotIndex) && HasEntry(manager, look.slotHash, look.sex);
    if (!dress || !infoGood || !(fixed || saved)) {
        if (look.leftOffTold) return;
        look.leftOffTold = true;
        Log("looks: bot slot %u has the body 0x%08X but the outfit is left off (function %d, fighter %d, model info %d, fixed outfit %d, saved outfit %d)",
            (unsigned)botSlot, (unsigned)model, dress != nullptr, ped != nullptr, (int)infoGood, (int)fixed, (int)saved);
        return;
    }
    {
        // (The game's own outfit work for a new body: 25 to 45 ms in the lab, a cost each respawn of a bot in a look.)
        PerfScope scope(PerfPart::Outfit);
        ((DressPedFn)dress)(manager, ped, look.slotIndex, 0, 0);
    }
    Log("looks: bot slot %u wears avatar slot %d (%s outfit)", (unsigned)botSlot, look.slotIndex, fixed ? "its fixed" : "the saved");
}

void LooksWork(void* thread, unsigned long nowMs) {
    const uint8_t* manager = Manager();
    for (uint32_t slot = 0; manager && slot < kBotSlots; ++slot) {
        Look& look = g_looks[slot];
        if (!look.model || !look.watched || look.logged >= kLogTimes || nowMs - look.lastLog < kLogEveryMs) continue;
        look.lastLog = nowMs;
        ++look.logged;
        Log("looks: bot slot %u's look after %d s: asked-for %d, fixed %u, plain-model-loaded %d", (unsigned)slot, look.logged,
            (int)Preloaded(manager, look.record), (unsigned)At<uint8_t>(look.record + kRecordFixed), (int)Call(thread, kHasModelLoaded, look.model).Bool());
    }
}

void LooksForget() {
    for (Look& look : g_looks) look = Look{};
}

}  // namespace kex
