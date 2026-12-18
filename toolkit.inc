// Max Payne 3 KEX, squad.cpp: the player's toolkit for bots. Included inside squad.cpp's own namespace, after Hides
// and before Think; what it keeps per bot and per match is in toolkit_state.inc.
//
// What a player has besides a gun, a bot now has too:
//  - a loadout like a player's of its level (ToolkitGive): its weapon at a level of its own, the attachments that
//    level gives, a second one in the other hand for some one-handed weapons, body armour, and items;
//  - Bursts, the multiplayer streaks, paid for with adrenaline from kills and hits (ToolkitBurst);
//  - a roll out of the line of fire when hit, with the story gunmen's roll (ToolkitRoll), the grab finisher from
//    close by (ToolkitGrapple), firing from a crouch at range (ToolkitCrouch);
//  - grenades of other kinds than the frag, thrown with the players' own throw (ToolkitThrowAnim);
//  - its voice: a taunt after a kill, a swear when hit hard, a word when it saved a team mate (Speak);
//  - the lobby's aiming option: with soft lock bots are a little sharper, with free aim and hardcore a little slower.
// The game keeps its own Bursts for network players only (their record hangs off the player's body), so a bot's are
// played here with what the game lets a script do: health, armour, the trigger, whom it sees.
// Each order the game may not carry out for these bodies is tried and judged in the match, as the cover and the
// point route are: a roll that does not move a bot, a grab that hurts nobody, a crouch the game does not show, a voice
// that does not play. The log says when one is given up.

const uint32_t kEnableWeaponAttachment = 0x46AF0A59, kIsWeaponAttachmentEnabled = 0xE188437A;  // (weapon, number, on), (weapon, number)
const uint32_t kSetAmmoInClip = 0xA54B0B10, kGetAmmoInPedWeapon = 0x0C755733;  // (body, weapon, rounds), (body, weapon)
// Lab probes: the game's dodge (body), may a body roll-dodge (body, yes), everybody's dodge chance (0-100); the game's
// fighters' own throw (yes), through their action tree (yes).
const uint32_t kTaskDodge = 0xE1931B3A, kSetCanRollDodge = 0xBD808BA0, kSetPedGlobalPercentDodgeChance = 0xE4641DD3;
const uint32_t kSetAiProjectileThrowEnabled = 0xEB576EAB, kSetAiProjectileThrowUseActionTree = 0x9E17D62C;
const uint32_t kAddArmourToPed = 0xF686B26E, kGetPedArmour = 0x2CE311A7;     // (body, amount), (body)
const uint32_t kRequestAnimDict = 0xDCA96950, kHasAnimDictLoaded = 0x05E6763C;  // (text, 0): streams a dictionary of animations / is it there
const uint32_t kTaskMeleeGrapple = 0x51B6927F, kIsPedFacingPed = 0x0B775838;  // (body, opponent, 1), (body, other, degrees)

const uint32_t kPlayPedAmbientSpeech = 0xB4EB114E, kIsAmbientSpeechPlaying = 0x1972E8AA;
const uint32_t kGetIsPlayerInBulletTime = 0x8E5084AD, kGetIsPlayerShootDodging = 0x1E8970C1;  // (player)
// A bot's Bullet Time as the human sees it (lab word nobtslow: not): in multiplayer a Bullet Time slows
// whoever the one who set it off can see, so a human in the bot's sight gets the slow motion for the Burst's time
// (the game's own time scale, at most kSlowMotionMostMs; the bot itself is slowed with them, as in the game). Put back
// at its end, when the human goes down, when the player leaves, and at the start of every match whatever it was.
// The look is the game's own bullet time on the human, as its Gang Wars stand-off gives every player
// (ACTIVATE_BULLET_TIME(0, 1.0, 1) / DEACTIVATE_BULLET_TIME(0, 0), the mode script's own words): the colours, the sound
// and the slow world a player knows from a Bullet Time (lab word nobtnative: the time scale alone, as before). The
// human's own bullet time is then not taken for one it set off itself (ToolkitMatchTick).
const uint32_t kSetTimeScale = 0xA7F84694, kGetTimeScale = 0x8CFD581F;
const uint32_t kActivateBulletTime = 0xFF9FE21C, kDeactivateBulletTime = 0x3C85EF7C;
const float kSlowMotionScale = 0.45f;
const unsigned long kSlowMotionMostMs = 3500;
const uint32_t kSetCurrentPedWeapon = 0xB8278882;  // (body, weapon, 1)
const uint32_t kIsPedDualWielding = 0x03418403;    // (body)


// ---- Loadout ---------------------------------------------------------------------------------------------------

// The game's attachment numbers (ENABLE_WEAPON_ATTACHMENT).
const char* const kAttachmentNames[] = {"clip", "clip 1", "clip 2", "clip 3", "clip 4", "clip 5", "extended magazine", "clip 7", "suppressor",
                                        "compensator", "bipod", "sniper scope", "red dot sight", "laser sight", "flashlight", "attachment 15",
                                        "explosive rounds", "armour-piercing rounds", "flechette rounds", "incendiary rounds", "gas block",
                                        "gas system", "match barrel", "magazine guide", "gold finish", "chrome finish"};
const int kAttachments = (int)(sizeof kAttachmentNames / sizeof kAttachmentNames[0]);
const int kExtendedMag = 6, kSuppressor = 8, kCompensator = 9, kBipod = 10, kScope = 11, kRedDot = 12, kLaser = 13, kArmourPiercing = 17,
          kGasBlock = 20, kGasSystem = 21, kBarrel = 22, kMagGuide = 23, kGold = 24;

// Only one of a kind fits a weapon: the loadout screen has one place each for the barrel (suppressor, compensator,
// match barrel), under the barrel (laser sight, extended magazine, magazine guide), the rail (red dot, scope), the
// inside (gas block, gas system) and the finish (loadoutscreen.xml, attribute slot). So a laser sight and an extended
// magazine never go together, nor a suppressor and a compensator.
int AttachmentPlace(int attachment) {
    if (attachment == kSuppressor || attachment == kCompensator || attachment == kBarrel) return 1;
    if (attachment == kScope || attachment == kRedDot) return 2;
    if (attachment == kLaser || attachment == kExtendedMag || attachment == kMagGuide || attachment == kBipod || attachment == 14) return 3;
    if (attachment <= 7) return 4;
    if (attachment >= 16 && attachment <= 19) return 5;
    if (attachment == kGasBlock || attachment == kGasSystem) return 6;
    if (attachment >= 24) return 7;
    return 8 + attachment;  // (one of its own)
}

// What each weapon can take, and from which of its levels: the game's own table (update.rpf common/data/
// weaponlevels.xml; a player's weapon gains levels with kills). Sniper rifles come with their scope; neither of them
// ever takes a suppressor, nor do the machine guns.
struct Rung {
    int attachment, level;  // level 0: end of the ladder
};
struct WeaponLadder {
    uint32_t hash;
    Rung rungs[8];
};
const WeaponLadder kWeaponLadders[] = {
    {0x183AA38D, {{kCompensator, 2}, {kGasBlock, 4}, {kBarrel, 7}}},                                                           // PISTOL_38
    {0x040DE373, {{kLaser, 2}, {kSuppressor, 3}, {kExtendedMag, 4}, {kCompensator, 5}, {kGasBlock, 7}, {kGasSystem, 8}, {kMagGuide, 9}}},  // PT92
    {0xCC9B512F, {{kLaser, 2}, {kSuppressor, 3}, {kExtendedMag, 4}, {kCompensator, 6}, {kGasBlock, 7}, {kGasSystem, 8}, {kMagGuide, 9}}},  // COLT1911
    {0x1B38D183, {{kRedDot, 2}, {kGasSystem, 4}, {kMagGuide, 6}, {kGasBlock, 8}}},                                             // DEAGLE
    {0xA8AF8476, {{kLaser, 2}, {kGasBlock, 3}, {kExtendedMag, 4}, {kGasSystem, 5}, {kBarrel, 7}, {kMagGuide, 9}}},             // GLOCK18
    {0xDB7A2147, {{kLaser, 2}, {kCompensator, 4}, {kBarrel, 6}}},                                                              // TAURUS608
    {0xD6CA055B, {{kLaser, 2}, {kCompensator, 3}, {kSuppressor, 4}, {kExtendedMag, 5}, {kGasBlock, 7}, {kBarrel, 8}, {kGasSystem, 9}}},  // MAC10
    {0x5818A173, {{kLaser, 2}, {kGasBlock, 3}, {kExtendedMag, 4}, {kMagGuide, 5}, {kGasSystem, 6}, {kSuppressor, 7}, {kBarrel, 8}}},     // MP5
    {0xAC4A0D35, {{kExtendedMag, 3}, {kBarrel, 5}, {kGasBlock, 7}, {kGasSystem, 8}, {kMagGuide, 9}}},                          // PM12
    {0x4731AEA4, {{kCompensator, 2}, {kExtendedMag, 3}, {kLaser, 4}, {kSuppressor, 5}, {kGasBlock, 6}, {kGasSystem, 7}, {kMagGuide, 8}}}, // UZI
    {0x75146205, {{kLaser, 2}, {kGasSystem, 3}, {kSuppressor, 4}, {kGasBlock, 5}, {kCompensator, 6}, {kBarrel, 7}, {kMagGuide, 8}}},    // FAMAE MT40
    {0xF5F785A7, {{kLaser, 2}, {kRedDot, 3}, {kGasBlock, 4}, {kGasSystem, 5}, {kBarrel, 6}}},                                   // MOSSBERG590
    {0x19E69EBD, {{kLaser, 2}, {kBarrel, 3}, {kGasBlock, 4}, {kGasSystem, 5}}},                                                // BENELLIM3
    {0x1EA4D45D, {{kLaser, 2}, {kGasSystem, 3}, {kBarrel, 4}, {kRedDot, 5}, {kGasBlock, 6}}},                                   // WINCHESTERSX3
    {0x6DFA071B, {}},                                                                                                           // DOUBLEBARREL
    {0xF4F9FED1, {{kLaser, 2}, {kGasSystem, 3}, {kRedDot, 4}, {kGasBlock, 5}, {kBarrel, 7}}},                                   // SPAS15
    {0xBFF084B9, {{kLaser, 2}, {kExtendedMag, 3}, {kSuppressor, 4}, {kGasBlock, 5}, {kGasSystem, 6}, {kMagGuide, 7}, {kBarrel, 8}}},     // AK47
    {0xC393F0CC, {{kLaser, 2}, {kSuppressor, 3}, {kBarrel, 4}, {kExtendedMag, 5}, {kGasBlock, 6}, {kGasSystem, 7}, {kMagGuide, 8}}},     // 97LC
    {0x4DFE88CD, {{kLaser, 2}, {kCompensator, 3}, {kExtendedMag, 4}, {kRedDot, 5}, {kBarrel, 6}, {kGasBlock, 7}, {kGasSystem, 8}, {kMagGuide, 9}}},  // FAL
    {0x036DE6A2, {{kLaser, 2}, {kSuppressor, 3}, {kGasBlock, 4}, {kBarrel, 5}, {kGasSystem, 6}, {kMagGuide, 7}}},              // G36K
    {0x2B351E15, {{kSuppressor, 2}, {kExtendedMag, 3}, {kCompensator, 4}, {kScope, 5}, {kGasBlock, 6}, {kGasSystem, 7}, {kMagGuide, 8}, {kBarrel, 9}}},  // RUG30
    {0x48F8EAEC, {{kCompensator, 2}, {kExtendedMag, 3}, {kGasBlock, 4}, {kGasSystem, 5}, {kMagGuide, 6}, {kBarrel, 7}}},       // SNIPER_M82
    {0x00A27A53, {{kExtendedMag, 2}, {kGasBlock, 3}, {kGasSystem, 4}, {kMagGuide, 5}, {kBarrel, 6}}},                          // SNIPER_SG1
    {0x130E6DFC, {{kGasSystem, 2}, {kGasBlock, 4}, {kBarrel, 6}, {kMagGuide, 8}}},                                              // MG_21E
    {0xF964263C, {{kGasBlock, 2}, {kGasSystem, 4}, {kBarrel, 6}, {kMagGuide, 8}}},                                              // MG_RPD
};
const Rung* LadderOf(const Weapon& weapon) {
    for (const WeaponLadder& one : kWeaponLadders) {
        if (one.hash == weapon.hash) return one.rungs;
    }
    return nullptr;
}
// How many attachments a bot asks for, by skill (from, to).
const int kAttachCounts[][2] = {{0, 1}, {1, 1}, {1, 2}, {2, 2}, {2, 3}, {3, 3}};
static_assert(sizeof kAttachCounts / sizeof kAttachCounts[0] == kSkillCount, "attachments per skill");
// The ones a persona takes first (0: none more).
const int kAttachLikes[][4] = {
    {0, 0, 0, 0},                                          // plain: the ladder's order
    {kExtendedMag, kLaser, kCompensator, kMagGuide},       // rusher
    {kBipod, kRedDot, kExtendedMag, kBarrel},              // anchor
    {kSuppressor, kLaser, kExtendedMag, 0},                // flanker
    {kRedDot, kBarrel, kCompensator, kExtendedMag},        // marksman
    {0, 0, 0, 0}, {0, 0, 0, 0},                            // objective, team player
    {kLaser, kCompensator, kMagGuide, 0},                  // duelist
    {0, 0, 0, 0}, {0, 0, 0, 0},                            // scavenger, grenadier
    {kExtendedMag, kLaser, kCompensator, kMagGuide},       // brawler
    {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0},              // newcomer, avenger, wildcard
};
static_assert(sizeof kAttachLikes / sizeof kAttachLikes[0] == sizeof kTraits / sizeof kTraits[0], "attachment likes per persona");

// What an attachment the game has put on does for the bot (its aim comes from the game's AI template, so a sight
// shows as more sure bursts).
void AttachmentWorks(Kit& kit, int attachment) {
    switch (attachment) {
        case kScope: kit.sureBonus += 6, kit.rangeTimes *= 1.15f; break;
        case kRedDot: case kCompensator: case kBipod: kit.sureBonus += 4; break;
        case kLaser: kit.sureBonus += 3; break;
        case kBarrel: kit.rangeTimes *= 1.15f; break;
        case kSuppressor: kit.suppressed = true, kit.rangeTimes *= 0.9f; break;
        case kExtendedMag: kit.burstTimes *= 1.25f; break;
        case kGasBlock: case kGasSystem: kit.pauseTimes *= 0.9f; break;
        case kMagGuide: kit.pauseTimes *= 0.85f; break;
        default: break;
    }
}

// Body armour: from which rank, how much, and how much it weighs.
struct Armour {
    const char* name;
    int rank, amount, weight;
};
const Armour kArmours[] = {{"no armour", 0, 0, 0}, {"light armour", 1, 15, 1}, {"medium armour", 12, 25, 2}, {"heavy armour", 26, 40, 3}};
// Weight class (0 light to 3 very heavy): how fast health comes back and after how long (a player of middle weight:
// the mode script's 11 a second after 6000 ms).
const float kRegenRates[] = {14.0f, 11.0f, 8.0f, 5.0f};
const unsigned long kRegenDelays[] = {4500, 6000, 7500, 9000};
const char* const kWeightNames[] = {"light", "medium", "heavy", "very heavy"};

// Items: from which rank, and what each does for a bot.
struct Item {
    uint32_t bit;
    const char* name;
    int rank;
};
const uint32_t kSetPedDamagedByTearGas = 0x8C2C034A;  // (body, yes/no)
const Item kItems[] = {
    {kItemSutures, "sutures", 1},                  // health starts coming back 1.5 s sooner
    {kItemPills, "pill bottle", 5},                // holds three painkillers instead of one (Loot)
    {kItemWalkie, "walkie-talkie", 8},             // hears a team mate's fight from twice as far (Called)
    {kItemFirstAid, "first aid kit", 10},          // health comes back 4 a second faster
    {kItemInjector, "autoinjector", 13},           // a quarter more adrenaline
    {kItemWatch, "pocket watch", 18},              // others' bullet time does not slow it
    {kItemIdCard, "ID card", 22},                  // sees through Sneaky, Paranoia does not take it
    {kItemListener, "listening device", 28},       // hears shots from half as far again
    {kItemHelmet, "helmet", 4},                    // a hit to the head costs less than a third of the extra (DamageWatch)
    {kItemGasMask, "gas mask", 4},                 // tear gas does not hurt it (the game's own SET_PED_DAMAGED_BY_TEAR_GAS)
    {kItemHollowPoints, "hollow points", 40},      // its rounds hurt an opponent without armour a sixth more (MindShoot)
};
const uint32_t kItemLikes[][3] = {
    {kItemSutures, kItemPills, kItemFirstAid},     // plain
    {kItemFirstAid, kItemSutures, kItemInjector},  // rusher
    {kItemHelmet, kItemPills, kItemFirstAid},      // anchor
    {kItemIdCard, kItemListener, kItemSutures},    // flanker
    {kItemWatch, kItemHollowPoints, kItemListener}, // marksman
    {kItemSutures, kItemFirstAid, kItemWalkie},    // objective
    {kItemWalkie, kItemFirstAid, kItemPills},      // team player
    {kItemHollowPoints, kItemWatch, kItemInjector}, // duelist
    {kItemPills, kItemInjector, kItemSutures},     // scavenger
    {kItemGasMask, kItemSutures, kItemFirstAid},   // grenadier
    {kItemHelmet, kItemFirstAid, kItemSutures},    // brawler
    {kItemPills, kItemSutures, kItemFirstAid},     // newcomer
    {kItemInjector, kItemListener, kItemSutures},  // avenger
    {kItemIdCard, kItemWatch, kItemInjector},      // wildcard
};
static_assert(sizeof kItemLikes / sizeof kItemLikes[0] == sizeof kTraits / sizeof kTraits[0], "item likes per persona");

// The persona whose tastes a bot follows (lab word "plain" or a plain bot: none).
Persona TasteOf(const Member& member) { return PersonaOf(member); }

bool Salty() { return SettingsNow().tone == ToneChoice::Salty && !LabOption("clean"); }

// Puts the attachments the bot asked for on the weapon in each of its hands.
// (The left hand's gun may be another one, with attachments of its own: kit.leftAttachments, put on when given.)
void PutAttachments(void* thread, const Member& member, uint32_t handle, uint32_t which, bool on) {
    for (int hand = 0; hand < (member.tk.dual ? 2 : 1); ++hand) {
        const int weapon = Call(thread, kGetWeaponFromHand, handle, hand, 0).Int();
        if (!weapon) continue;
        const uint32_t these = hand == 1 && member.tk.left && member.tk.left != member.weapon && on ? member.tk.leftAttachments & which : which;
        for (int a = 0; a < kAttachments; ++a) {
            if (these & (1u << a)) Call(thread, kEnableWeaponAttachment, weapon, a, on ? 1 : 0);
        }
    }
}

void ChooseBurst(Member& member);

// The weapon the bot was given (in both hands when it carries two) and its attachments, once more: another came into
// its hand after it was armed (squad.cpp HandLook).
void ToolkitGiveAgain(void* thread, Member& member, uint32_t handle) {
    const Kit& kit = member.tk;
    if (kit.dual) Call(thread, kGiveWeaponToPedHand, handle, (kit.left ? kit.left : member.weapon)->hash, kStartAmmo, 1);
    Call(thread, kGiveWeaponToPedHand, handle, member.weapon->hash, kStartAmmo, 0);
    PutAttachments(thread, member, handle, kit.attachmentsOn, true);
}

// A weapon's own level for a bot of this level: the gun it plays with is its favourite and has been levelled up since
// soon after its rank brought it (a level-47 player's Desert Eagle, there from rank 40, is at its top); others less.
int WeaponLevelFor(int level, const Weapon& weapon, bool favourite) {
    const int over = level - weapon.rank;
    return std::max(1, std::min(10, favourite ? 4 + over : 1 + over / 3));
}

// Mixed pairs players carry in their two sidearm slots (the second is the left hand's: it needs its own dual-wield
// level, weaponlevels.xml), by the right hand's gun. The owner's example first: a Desert Eagle with a sawn-off.
struct SidearmPair {
    const char* right;
    const char* left;
};
const SidearmPair kMixedPairs[] = {
    {"PISTOL_DEAGLE", "SHOTGUN_DOUBLEBARREL"}, {"SHOTGUN_DOUBLEBARREL", "PISTOL_DEAGLE"}, {"PISTOL_DEAGLE", "PISTOL_TAURUS608"},
    {"SMG_UZI", "SMG_MAC10"}, {"SMG_MAC10", "SMG_UZI"}, {"PISTOL_GLOCK18", "PISTOL_PT92"}, {"PISTOL_COLT1911", "PISTOL_DEAGLE"},
    {"SMG_PM12", "SMG_UZI"}, {"PISTOL_38", "PISTOL_TAURUS608"}, {"SMG_MAC10", "SHOTGUN_DOUBLEBARREL"}, {"PISTOL_TAURUS608", "SHOTGUN_DOUBLEBARREL"},
};
const Weapon* WeaponNamed(const char* name) {
    for (const Weapon& one : kWeapons) {
        if (!strcmp(one.name, name)) return &one;
    }
    return nullptr;
}
bool WeaponCarried(const Member& member, const Weapon& weapon) {
    const int index = (int)(&weapon - kWeapons);
    return index >= 0 && index < kWeaponCount && WeaponAllowed(member, index);
}

// The attachments a bot asks for on one weapon at this level: the ones its persona likes first, then the weapon's own
// ladder, as many as its skill takes, one in each place.
uint32_t ChooseAttachments(const Member& member, const Weapon& weapon, int weaponLevel, Persona taste, int skill) {
    const Rung* ladder = LadderOf(weapon);
    if (!ladder) return 0;
    const int count = kAttachCounts[skill][0] + (int)Dice((uint32_t)(kAttachCounts[skill][1] - kAttachCounts[skill][0] + 1));
    uint32_t chosen = 0, places = 0;
    int taken = 0;
    auto take = [&](int attachment) {
        if (taken >= count || (chosen & (1u << attachment)) || (places & (1u << AttachmentPlace(attachment)))) return;
        for (int i = 0; i < 8 && ladder[i].level; ++i) {
            if (ladder[i].attachment != attachment) continue;
            if (ladder[i].level > weaponLevel) return;
            chosen |= 1u << attachment;
            places |= 1u << AttachmentPlace(attachment);
            ++taken;
            return;
        }
    };
    for (const int like : kAttachLikes[(int)taste]) {
        if (like) take(like);
    }
    for (int i = 0; i < 8 && ladder[i].level; ++i) take(ladder[i].attachment);
    if (taste == Persona::Duelist && weaponLevel >= 10) chosen |= 1u << kGold;
    (void)member;
    return chosen;
}

// The holster the mode scripts put a sidearm in (Dead Men Walking's enemies: GIVE_WEAPON_TO_PED_HOLSTER(..., 5)).
const int kSidearmHolster = 5;

// The rest of a player's loadout around the gun it plays with (member.weapon), within the loadout screen's weight
// squares (15, one more a few ranks at a time up to 26): a two-handed gun goes with a sidearm in the right slot,
// switched to up close; a sidearm may have a second one in the left slot, the same gun or another (mixed).
const float kLoadoutSquares = 15.0f, kSquaresMost = 26.0f;
void ChooseSidearms(Member& member, int level, Persona taste, bool full) {
    Kit& kit = member.tk;
    const Weapon& main = *member.weapon;
    kit.left = kit.side = nullptr;
    kit.dual = false;
    if (!full || member.special) return;
    const float room = std::min(kSquaresMost, kLoadoutSquares + (float)std::max(0, level - 10) / 4.0f) - main.squares;
    const bool likesTwo = taste == Persona::Duelist || taste == Persona::Rusher || taste == Persona::Brawler;
    if (main.hands == 1) {
        if (LabOption("nodual")) return;
        // Left hand: a mixed pair now and then (more for the ones who like two guns), else the same gun.
        const Weapon* left = nullptr;
        if (Dice(100) < (likesTwo ? 55u : 30u)) {
            const int start = (int)Dice((uint32_t)(sizeof kMixedPairs / sizeof kMixedPairs[0]));
            for (int i = 0; i < (int)(sizeof kMixedPairs / sizeof kMixedPairs[0]) && !left; ++i) {
                const SidearmPair& pair = kMixedPairs[(start + i) % (int)(sizeof kMixedPairs / sizeof kMixedPairs[0])];
                const Weapon* other = WeaponNamed(pair.left);
                if (strcmp(pair.right, main.name) || !other || !other->dual || !WeaponCarried(member, *other)) continue;
                if (WeaponLevelFor(level, *other, true) >= other->dual && other->squares <= room) left = other;
            }
        }
        if (!left && main.dual && WeaponLevelFor(level, main, true) >= main.dual && main.squares <= room && (likesTwo || Dice(2))) left = &main;
        if (left) {
            kit.left = left;
            kit.dual = true;
            kit.leftLevel = WeaponLevelFor(level, *left, true);
        }
        return;
    }
    // A two-handed gun: a pistol in the right slot, drawn by how much players favour it (the stronger bots lean harder
    // toward the favourites), so sidearms vary from bot to bot.
    const Weapon* best = nullptr;
    const int skill = (int)(member.skill - kSkills);
    uint32_t total = 0;
    for (const Weapon& one : kWeapons) {
        if (one.hands != 1 || strncmp(one.name, "PISTOL", 6) || one.squares > room || !WeaponCarried(member, one)) continue;
        const uint32_t favour = (uint32_t)std::max(1, kMeta[&one - kWeapons]), weight = skill >= 2 ? favour * favour : favour;
        total += weight;
        if (Dice(total) < weight) best = &one;  // (one pass: each pistol kept with its share of the weights so far)
    }
    if (best) kit.side = best, kit.sideLevel = WeaponLevelFor(level, *best, false);
}

// Arms a new body the way a player of its level comes into a match. Gives the weapon in its hand (0: none).
uint32_t ToolkitGive(void* thread, Member& member, uint32_t handle) {
    Kit& kit = member.tk;
    const Weapon& weapon = *member.weapon;
    const int level = LevelOf(member.skill, member.name), skill = (int)(member.skill - kSkills);
    const Persona taste = TasteOf(member);
    const bool full = !LabOption("nokit");
    kit.weaponLevel = WeaponLevelFor(level, weapon, true);
    kit.attachments = kit.attachmentsOn = kit.items = kit.leftAttachments = 0;
    kit.armour = 0;
    kit.sureBonus = 0;
    kit.rangeTimes = kit.burstTimes = kit.pauseTimes = 1.0f;
    kit.suppressed = kit.happyGun = kit.happyRounds = kit.stripped = false;
    kit.ownWeapon = nullptr;
    ChooseSidearms(member, level, taste, full);
    // The sidearm of a two-handed gun first, in its holster; then the left hand's gun, then the right's.
    if (kit.side) Call(thread, kGiveWeaponToPedHolster, handle, kit.side->hash, kStartAmmo / 2, kSidearmHolster);
    if (kit.left) Call(thread, kGiveWeaponToPedHand, handle, kit.left->hash, kStartAmmo, 1);
    Call(thread, kGiveWeaponToPedHand, handle, weapon.hash, kStartAmmo, 0);
    if (kit.side) Call(thread, kSetCurrentPedWeapon, handle, weapon.hash, 1);
    const int held = Call(thread, kGetWeaponFromHand, handle, 0, 0).Int();
    const uint32_t inHand = held ? (uint32_t)Call(thread, kGetWeaponType, held).Int() : 0;
    if (kit.left && LabOption("duallog")) {
        Log("squad: %s holds %s and %s: the game says dual wielding %d", member.name, weapon.name, kit.left->name,
            (int)Call(thread, kIsPedDualWielding, handle).Bool());
    }
    if (full && held && !LabOption("noattach")) {
        kit.attachments = ChooseAttachments(member, weapon, kit.weaponLevel, taste, skill);
        if (kit.left && kit.left != &weapon) kit.leftAttachments = ChooseAttachments(member, *kit.left, kit.leftLevel, taste, skill);
        else if (kit.left) kit.leftAttachments = kit.attachments;
        PutAttachments(thread, member, handle, kit.attachments, true);
        for (int a = 0; a < kAttachments; ++a) {
            if (!(kit.attachments & (1u << a))) continue;
            ++g.tk.attachAsked;
            if (!Call(thread, kIsWeaponAttachmentEnabled, held, a).Bool()) continue;
            ++g.tk.attachTaken;
            kit.attachmentsOn |= 1u << a;
            AttachmentWorks(kit, a);
        }
    }
    if (kit.left && kit.left != &weapon && kit.leftAttachments) PutAttachments(thread, member, handle, kit.leftAttachments, true);
    // Armour: what its persona would wear, as far as its rank goes.
    int armour = 2;
    if (taste == Persona::Anchor || taste == Persona::Brawler || taste == Persona::Objective) armour = 3;
    else if (taste == Persona::Flanker || taste == Persona::Rusher || taste == Persona::Marksman || taste == Persona::Duelist) armour = 1;
    else if (taste == Persona::Newcomer) armour = 0;
    else if (taste == Persona::Wildcard) armour = (int)Dice(4);
    while (armour > 0 && level < kArmours[armour].rank && !LabOption("anyrank")) --armour;
    if (!full || LabOption("noarmour")) armour = 0;
    kit.armour = armour;
    if (armour) {
        Call(thread, kAddArmourToPed, handle, kArmours[armour].amount);
        if (g.tk.armourLogged < 3) {
            ++g.tk.armourLogged;
            Log("squad: %s puts on %s (%d); the game says its armour is %d", member.name, kArmours[armour].name, kArmours[armour].amount,
                Call(thread, kGetPedArmour, handle).Int());
        }
    }
    // Items: one, two from level 16, three from level 25; the ones its persona likes, then any its rank allows.
    if (full && !LabOption("noitems")) {
        const int room = 1 + (level >= 16) + (level >= 25);
        int carried = 0;
        const int place = (int)(&member - g.members);
        for (int i = 0; i < 3 + (int)(sizeof kItems / sizeof kItems[0]) && carried < room; ++i) {
            const uint32_t bit = i < 3 ? kItemLikes[(int)taste][(i + (taste == Persona::Plain ? place : 0)) % 3] : kItems[i - 3].bit;
            if (kit.items & bit) continue;
            for (const Item& item : kItems) {
                if (item.bit == bit && (level >= item.rank || LabOption("anyrank"))) kit.items |= bit, ++carried;
            }
        }
    }
    Call(thread, kSetPedDamagedByTearGas, handle, kit.items & kItemGasMask ? 0 : 1);
    const float squares = weapon.squares + (kit.left ? kit.left->squares : 0.0f) + (kit.side ? kit.side->squares : 0.0f);
    const int load = (squares <= 3.0f ? 0 : squares <= 6.0f ? 1 : squares <= 9.0f ? 2 : 3) + kArmours[armour].weight;
    kit.weight = load <= 1 ? 0 : load <= 3 ? 1 : load <= 5 ? 2 : 3;
    kit.regenRate = kRegenRates[kit.weight] + (kit.items & kItemFirstAid ? 4.0f : 0.0f);
    kit.regenDelay = kRegenDelays[kit.weight] - (kit.items & kItemSutures ? 1500 : 0);
    if (kit.burst == Burst::None) ChooseBurst(member);
    if (member.lives == 1 || LabOption("kitlog")) {
        char attached[192] = "none", items[128] = "none";
        size_t used = 0;
        for (int a = 0; a < kAttachments && used < sizeof attached - 32; ++a) {
            if (kit.attachments & (1u << a)) used += (size_t)snprintf(attached + used, sizeof attached - used, "%s%s%s", used ? ", " : "", kAttachmentNames[a],
                                                                     kit.attachmentsOn & (1u << a) ? "" : " (not shown)");
        }
        used = 0;
        for (const Item& item : kItems) {
            if (kit.items & item.bit) used += (size_t)snprintf(items + used, sizeof items - used, "%s%s", used ? ", " : "", item.name);
        }
        char second[96] = "";
        if (kit.left && kit.left != &weapon) snprintf(second, sizeof second, " and %s in the left hand (level %d)", kit.left->name, kit.leftLevel);
        else if (kit.side) snprintf(second, sizeof second, "; sidearm %s (level %d)", kit.side->name, kit.sideLevel);
        Log("squad: %s's kit: %s%s at weapon level %d%s; attachments: %s; %s; items: %s; %s weight (health back %.0f a second after %.1f s)",
            member.name, kit.left == &weapon ? "two " : "", weapon.name, kit.weaponLevel, second, attached, kArmours[armour].name, items, kWeightNames[kit.weight],
            kit.regenRate, kit.regenDelay / 1000.0f);
    }
    return inHand;
}

// ---- Bursts ----------------------------------------------------------------------------------------------------

struct BurstKind {
    const char* name;
    int ranks[3];             // the rank at which each of its three levels is there
    unsigned long lasts[3];   // how long it runs at each level (0: it acts at once)
    bool teams;               // it only means something in a team mode
};
const BurstKind kBursts[kBurstKinds] = {
    {"Bullet Time", {6, 11, 18}, {2500, 4000, 6000}, false},
    {"Paranoia", {7, 9, 13}, {10000, 15000, 20000}, true},
    {"Sneaky", {8, 25, 34}, {10000, 20000, 30000}, false},
    {"Big Dog", {1, 10, 20}, {0, 0, 0}, false},
    {"Trigger Happy", {3, 15, 27}, {20000, 20000, 20000}, false},
    {"Intuition", {12, 22, 31}, {10000, 20000, 30000}, false},
    {"Weapon Dealer", {32, 39, 43}, {20000, 20000, 20000}, false},
    {"Weapon Double-Dealer", {42, 45, 48}, {0, 0, 0}, false},
    {"Fresh Blood", {16, 24, 36}, {0, 0, 0}, false},
    {"Unstoppable", {20, 30, 40}, {0, 0, 0}, false},
};
// The three a persona likes, first first; plain bots differ by their place.
const Burst kBurstLikes[][3] = {
    {Burst::BigDog, Burst::TriggerHappy, Burst::BulletTime},        // plain
    {Burst::TriggerHappy, Burst::FreshBlood, Burst::BigDog},        // rusher
    {Burst::BigDog, Burst::WeaponDealer, Burst::TriggerHappy},      // anchor
    {Burst::Sneaky, Burst::Paranoia, Burst::BigDog},                // flanker
    {Burst::BulletTime, Burst::Intuition, Burst::TriggerHappy},     // marksman
    {Burst::BigDog, Burst::WeaponDealer, Burst::TriggerHappy},      // objective
    {Burst::BigDog, Burst::WeaponDealer, Burst::Paranoia},          // team player
    {Burst::BulletTime, Burst::TriggerHappy, Burst::Intuition},     // duelist
    {Burst::WeaponDealer, Burst::FreshBlood, Burst::BigDog},        // scavenger
    {Burst::TriggerHappy, Burst::DoubleDealer, Burst::BigDog},      // grenadier
    {Burst::FreshBlood, Burst::TriggerHappy, Burst::BigDog},        // brawler
    {Burst::BigDog, Burst::TriggerHappy, Burst::BigDog},            // newcomer
    {Burst::Intuition, Burst::BulletTime, Burst::TriggerHappy},     // avenger
    {Burst::Paranoia, Burst::Sneaky, Burst::BulletTime},            // wildcard
};
static_assert(sizeof kBurstLikes / sizeof kBurstLikes[0] == sizeof kTraits / sizeof kTraits[0], "burst likes per persona");
const Burst kPlainBursts[][3] = {{Burst::BigDog, Burst::TriggerHappy, Burst::BulletTime},
                                 {Burst::TriggerHappy, Burst::BulletTime, Burst::BigDog},
                                 {Burst::BulletTime, Burst::Intuition, Burst::BigDog},
                                 {Burst::Sneaky, Burst::BigDog, Burst::TriggerHappy}};
const int kBurstPatience[] = {1, 1, 2, 2, 3, 3};  // per skill: segments it saves up before it uses its Burst (unless it is in trouble)
static_assert(sizeof kBurstPatience / sizeof kBurstPatience[0] == kSkillCount, "patience per skill");
const unsigned long kBurstEveryMs = 10000;
const float kAdrenalineKill = 0.6f, kAdrenalinePer40 = 0.1f;  // (and kAdrenalineLoot, at the top of squad.cpp)
const float kBigDogNear = 15.0f, kBulletTimeReach = 50.0f, kDealerNear = 15.0f, kDoubleDealerNear = 30.0f, kSneakyNear = 4.0f;
const int kBigDogArmour = 25;
const int kFreshBloodArmour[] = {20, 35, 50}, kUnstoppableArmour[] = {40, 70, 100};
const int kSlowShootRate = 40;  // a bot in someone's bullet time pulls the trigger this fast (of 100)
const uint32_t kHappyGun = kPassosWeapon;  // the light machine gun Trigger Happy lends from its second level
const int kHappyAmmo = 400;

bool BurstsOn() { return SettingsNow().bursts && !LabOption("nobursts"); }

// The game's number of each Burst (the mode script's SEV_MP_LAUNCHSTREAK and its announcer list), in Burst's order;
// 0: none in the game (Unstoppable is the plugin's own), played by the plugin alone.
const int kGameStreak[] = {1, 2, 5, 3, 14, 4, 9, 10, 7, 0};
static_assert(sizeof kGameStreak / sizeof kGameStreak[0] == kBurstKinds, "game number per Burst");

// A bot's Burst: the first its persona likes that its level has and that fewer than kBurstShare other bots of the match
// already play; when its likes are all taken, the first in the game's own order of the Bursts the game shows that its
// level has and fewer than kBurstShare play (the owner saw the same one or two Bursts all match, 2026-12-06). Unstoppable, the plugin's own, is no persona's.
const int kBurstShare = 2;
bool BurstFits(Burst burst, int level) {
    const BurstKind& kind = kBursts[(int)burst];
    return !(kind.teams && g.deathmatch) && (level >= kind.ranks[0] || LabOption("anyrank"));
}
void ChooseBurst(Member& member) {
    Kit& kit = member.tk;
    const int level = LevelOf(member.skill, member.name);
    const Persona taste = TasteOf(member);
    const Burst* likes = taste == Persona::Plain ? kPlainBursts[(&member - g.members) % 4] : kBurstLikes[(int)taste];
    int played[kBurstKinds] = {};
    for (int i = 0; i < g.count; ++i) {
        if (&g.members[i] != &member && g.members[i].tk.burst != Burst::None) ++played[(int)g.members[i].tk.burst];
    }
    kit.burst = Burst::None;
    for (int i = 0; i < 3 && kit.burst == Burst::None; ++i) {
        if (BurstFits(likes[i], level) && (played[(int)likes[i]] < kBurstShare || LabOption("burstlikes"))) kit.burst = likes[i];
    }
    for (int i = 0; i < kBurstKinds && kit.burst == Burst::None; ++i) {
        if (kGameStreak[i] && BurstFits((Burst)i, level) && played[i] < kBurstShare) kit.burst = (Burst)i;
    }
    if (kit.burst == Burst::None) kit.burst = BurstFits(likes[0], level) ? likes[0] : Burst::BigDog;
    kit.burstLevels = 0;
    for (const int rank : kBursts[(int)kit.burst].ranks) kit.burstLevels += level >= rank || LabOption("anyrank") ? 1 : 0;
    if (!kit.burstLevels) kit.burstLevels = 1;
    Log("squad: %s plays with the Burst %s (%d of its 3 levels; level %d)", member.name, kBursts[(int)kit.burst].name, kit.burstLevels, level);
}

void ToolkitAdrenaline(Member& member, float amount) {
    if (member.tk.items & kItemInjector) amount *= 1.25f;
    member.tk.adrenaline = std::min(3.0f, member.tk.adrenaline + amount);
}

// Whether the player in `slot` is on the other side from this bot.
bool Against(const Member& member, uint32_t slot) {
    if (slot == member.slot) return false;
    const int team = TeamOf(member.slot);
    return team < 0 || (g.openSeason && team == 0) || TeamOf(slot) != team;
}

// Slows a bot as a player's bullet time slows everyone in its sight: a slower trigger, slower reactions, no sure
// bursts (ToolkitSure, ToolkitReactMs, ToolkitPauseMs), until then.
void Slow(void* thread, Member& other, uint32_t handle, unsigned long until) {
    if (other.tk.items & kItemWatch) return;
    other.tk.slowUntil = std::max(other.tk.slowUntil, until);
    if (other.tk.slowRate) return;
    other.tk.slowRate = true;
    Call(thread, kSetPedShootRate, handle, kSlowShootRate);
}

// Paranoia: the bot's body sees its own team as opponents (its own group, set against both teams' groups) until
// paranoidUntil; then it is put back into its team's group.
void Paranoid(void* thread, Member& member, uint32_t handle, bool on) {
    if (!on) {
        member.group = -1;
        TakeSide(thread, member, handle, TeamOf(member.slot));
        return;
    }
    const int group = kFirstPlayerGroup + (int)member.slot;
    member.group = group;
    Call(thread, kSetPedRelationshipGroup, handle, group);
    for (int other = kFirstTeamGroup; other < kFirstTeamGroup + 2; ++other) {
        Call(thread, kSetRelationshipBetweenRelGroups, kHate, group, other);
        Call(thread, kSetRelationshipBetweenRelGroups, kHate, other, group);
    }
}

void Heal(void* thread, uint32_t handle, Member* bot, int armour) {
    const int health = Call(thread, kGetPedHealth, handle).Int();
    if (health > 0 && health < kFullHealth) Call(thread, kSetPedHealth, handle, kFullHealth, 0);
    if (armour) Call(thread, kAddArmourToPed, handle, armour);
    if (bot && health > 0) bot->health = kFullHealth;
}

void EndBurst(void* thread, Member& member, uint32_t handle) {
    Kit& kit = member.tk;
    if (kit.happyGun && kit.ownWeapon) {
        Call(thread, kRemoveWeaponFromPed, handle, kHappyGun);
        member.weapon = kit.ownWeapon;
        if (kit.dual) Call(thread, kGiveWeaponToPedHand, handle, member.weapon->hash, kStartAmmo / 2, 1);
        Call(thread, kGiveWeaponToPedHand, handle, member.weapon->hash, kStartAmmo / 2, 0);
        Call(thread, kSetCurrentPedWeapon, handle, member.weapon->hash, 1);
        PutAttachments(thread, member, handle, kit.attachmentsOn, true);
        Call(thread, kSetPedCombatRangeMax, handle, member.weapon->range);
    }
    if (kit.happyRounds && !(kit.attachmentsOn & (1u << kArmourPiercing))) PutAttachments(thread, member, handle, 1u << kArmourPiercing, false);
    kit.happyGun = kit.happyRounds = false;
    kit.ownWeapon = nullptr;
    if (LabOption("burstlog")) Log("squad: %s's %s is over", member.name, kBursts[(int)kit.active].name);
    kit.active = Burst::None;
}

// A bot's running Bullet Time and the human: once the human is in its sight within kBulletTimeReach (at its start or
// any moment while it runs; lab word btslowany: wherever the human is), the human's game goes into the slow motion
// until the Burst ends, at most kSlowMotionMostMs. True when it did so now.
bool BulletTimeOnHuman(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    Kit& kit = member.tk;
    if (kit.btOnHuman || g.tk.slowMotionUntil || LabOption("nobtslow") || HumanOutOfPlay() || !g.player || !Living(thread, g.player) || !Against(member, 0)) return false;
    if (!LabOption("btslowany") &&
        (Between(Where(thread, g.player), here) > kBulletTimeReach || !Call(thread, kHasPedClearLosToPed, handle, g.player).Bool())) return false;
    kit.btOnHuman = true;
    const bool native = !LabOption("nobtnative") && Call(thread, kActivateBulletTime, 0, 1.0f, 1).ok;
    if (!Call(thread, kSetTimeScale, kSlowMotionScale).ok && !native) return false;
    g.tk.nativeSlow = native;
    g.tk.slowMotionUntil = std::min(kit.activeUntil, now + kSlowMotionMostMs);
    if (!g.tk.slowMotionUntil) g.tk.slowMotionUntil = 1;
    ++g.tk.slowMotions;
    if (native) ++g.tk.nativeSlows;
    if (LabOption("burstshot") && g.dm.burstShots < 6) g.dm.burstShotAt = now + 400;
    const CommandResult scale = Call(thread, kGetTimeScale);
    Log("squad: %s's Bullet Time has the human in its sight: the game's bullet time on the human %s, the game runs at %.2f for %lu ms "
        "(the game says %.2f, human in bullet time %d)", member.name, native ? "on" : "off", kSlowMotionScale, g.tk.slowMotionUntil - now,
        scale.ok ? scale.Float() : -1.0f, (int)Call(thread, kGetIsPlayerInBulletTime, Call(thread, kGetPlayerId).Int()).Bool());
    return true;
}

// Lab word btfilm: the lab's film shows a Bullet Time the way a player in the match sees one. In the lab the human is
// the camera, out of play, so a bot's Bullet Time slowed nothing on film (owner 2026-12-18: "I do not see that the
// bullet times actually slow down time"). Now, once a bot's Bullet Time runs and the camera's bot is that bot or in its
// sight within kBulletTimeReach, the game runs slow (and the game's own bullet time look on the camera) until the Burst
// ends, at most kSlowMotionMostMs. Lab games only: the word is a lab word.
bool SpecFollows(const Member& member);  // (spectate.inc)
void BulletTimeOnFilm(void* thread, unsigned long now) {
    if (g.tk.slowMotionUntil) return;
    bool any = false;  // (a Bullet Time running not yet on film: memory only, before any look at the game)
    for (int i = 0; i < g.count && !any; ++i) {
        const Kit& kit = g.members[i].tk;
        any = kit.active == Burst::BulletTime && !kit.btOnHuman && now < kit.activeUntil;
    }
    if (!any || !LabOption("btfilm")) return;
    int follow = -1;
    for (int i = 0; i < g.count && follow < 0; ++i) {
        if (SpecFollows(g.members[i])) follow = i;
    }
    if (follow < 0) return;
    const Member& camera = g.members[follow];
    const uint32_t cameraBody = BridgeSlotHandle(camera.slot);
    if (!cameraBody || !Living(thread, cameraBody)) return;
    for (int i = 0; i < g.count; ++i) {
        Member& member = g.members[i];
        Kit& kit = member.tk;
        if (kit.active != Burst::BulletTime || kit.btOnHuman || member.step != Step::Fighting || member.hurt || now >= kit.activeUntil) continue;
        const uint32_t body = BridgeSlotHandle(member.slot);
        const bool own = &member == &camera;
        if (!own && (!body || Between(member.at, camera.at) > kBulletTimeReach || !Call(thread, kHasPedClearLosToPed, cameraBody, body).Bool())) continue;
        kit.btOnHuman = true;  // (once a Burst)
        const bool native = !LabOption("nobtnative") && Call(thread, kActivateBulletTime, 0, 1.0f, 1).ok;
        Call(thread, kSetTimeScale, kSlowMotionScale);
        g.tk.nativeSlow = native;
        g.tk.filmSlow = true;
        g.tk.slowMotionUntil = std::min(kit.activeUntil, now + kSlowMotionMostMs);
        if (!g.tk.slowMotionUntil) g.tk.slowMotionUntil = 1;
        ++g.tk.filmSlows;
        const CommandResult scale = Call(thread, kGetTimeScale);
        Log("squad: %s's Bullet Time %s: the game runs at %.2f for %lu ms on film (the game says %.2f, bullet time look %s)", member.name,
            own ? "is the camera's bot's own" : "has the camera's bot in its sight", kSlowMotionScale, g.tk.slowMotionUntil - now,
            scale.ok ? scale.Float() : -1.0f, native ? "on" : "off");
        return;
    }
}

// Plays the bot's Burst at this level (1 to 3).
void StartBurst(void* thread, Member& member, uint32_t handle, const Spot& here, int level, unsigned long now) {
    Kit& kit = member.tk;
    const BurstKind& kind = kBursts[(int)kit.burst];
    const unsigned long until = now + kind.lasts[level - 1];
    kit.adrenaline -= (float)level;
    kit.lastBurstAt = now;
    kit.active = kit.burst, kit.activeLevel = level, kit.activeUntil = until;
    ++g.tk.bursts[(int)kit.burst];
    const int team = TeamOf(member.slot);
    const bool teams = team >= 0 && !(g.openSeason && team == 0);
    int touched = 0;
    switch (kit.burst) {
        case Burst::BulletTime:
            kit.sureUntil = until;
            kit.btOnHuman = false;
            if (BulletTimeOnHuman(thread, member, handle, here, now)) ++touched;
            for (int i = 0; i < g.count; ++i) {
                Member& other = g.members[i];
                if (&other == &member || other.step != Step::Fighting || other.hurt || !Against(member, other.slot)) continue;
                const uint32_t body = BridgeSlotHandle(other.slot);
                if (Between(other.at, here) > kBulletTimeReach || !Call(thread, kHasPedClearLosToPed, body, handle).Bool()) continue;
                Slow(thread, other, body, until);
                ++touched;
            }
            break;
        case Burst::Paranoia:
            for (int i = 0; i < g.count; ++i) {
                Member& other = g.members[i];
                if (other.step != Step::Fighting || other.hurt || !Against(member, other.slot) || TeamOf(other.slot) < 0 || (other.tk.items & kItemIdCard)) continue;
                if (!other.tk.paranoidUntil) Paranoid(thread, other, BridgeSlotHandle(other.slot), true);
                other.tk.paranoidUntil = until;
                ++touched;
            }
            break;
        case Burst::Sneaky: kit.sneakyUntil = until; break;
        case Burst::BigDog:
            Heal(thread, handle, &member, kBigDogArmour);
            for (uint32_t slot = 0; teams && slot < kSlots; ++slot) {
                if (slot == member.slot || TeamOf(slot) != team) continue;
                const uint32_t body = BridgeSlotHandle(slot);
                if (!body || !Living(thread, body)) continue;
                const float away = Between(Where(thread, body), here);
                const bool reach = level >= 3 || away <= kBigDogNear || (level == 2 && Call(thread, kHasPedClearLosToPed, handle, body).Bool());
                if (!reach) continue;
                Heal(thread, body, MemberIn(slot), kBigDogArmour);
                ++touched;
            }
            break;
        case Burst::TriggerHappy: {
            const bool lend = level >= 2 && !member.special && !LabOption("onegun") && Call(thread, kHasWeaponLoaded, kHappyGun).Bool();
            kit.sureUntil = until;
            if (lend) {
                kit.ownWeapon = member.weapon;
                Call(thread, kGiveWeaponToPedHand, handle, kHappyGun, kHappyAmmo, 0);
                for (const Weapon& one : kWeapons) {
                    if (one.hash == kHappyGun) member.weapon = &one;
                }
                Call(thread, kSetPedCombatRangeMax, handle, member.weapon->range);
                kit.happyGun = true;
            } else {
                PutAttachments(thread, member, handle, 1u << kArmourPiercing, true);
                kit.happyRounds = true;
            }
            break;
        }
        case Burst::Intuition: kit.intuitionUntil = until; break;
        case Burst::WeaponDealer:
            kit.dealerUntil = until;
            Call(thread, kAddAmmoToPed, handle, member.weapon->hash, kStartAmmo, 0);
            for (int i = 0; teams && i < g.count; ++i) {
                Member& other = g.members[i];
                if (&other == &member || other.step != Step::Fighting || TeamOf(other.slot) != team) continue;
                if (level < 3 && Between(other.at, here) > kDealerNear) continue;
                other.tk.dealerUntil = until;
                Call(thread, kAddAmmoToPed, BridgeSlotHandle(other.slot), other.weapon->hash, kStartAmmo, 0);
                if (level >= 2 && other.grenades <= 0) other.grenades = 1;
                ++touched;
            }
            break;
        case Burst::DoubleDealer:
            for (int i = 0; i < g.count; ++i) {
                Member& other = g.members[i];
                if (other.step != Step::Fighting || other.hurt || !Against(member, other.slot)) continue;
                const uint32_t body = BridgeSlotHandle(other.slot);
                const float away = Between(other.at, here);
                if (level == 1 && away > kDoubleDealerNear) continue;
                if (level == 2 && away > kSeeWithin && !Call(thread, kHasPedClearLosToPed, handle, body).Bool()) continue;
                Call(thread, kSetAmmoInClip, body, other.weapon->hash, 0);
                if (level >= 2 && other.tk.attachmentsOn) {
                    PutAttachments(thread, other, body, other.tk.attachmentsOn, false);
                    other.tk.attachmentsOn = 0;
                    other.tk.sureBonus = 0;
                    other.tk.rangeTimes = other.tk.burstTimes = other.tk.pauseTimes = 1.0f;
                    other.tk.suppressed = false;
                    other.tk.stripped = true;
                }
                ++touched;
            }
            break;
        case Burst::FreshBlood: Heal(thread, handle, &member, kFreshBloodArmour[level - 1]); break;
        case Burst::Unstoppable: Call(thread, kAddArmourToPed, handle, kUnstoppableArmour[level - 1]); break;
        default: break;
    }
    if (!kind.lasts[level - 1]) kit.active = Burst::None;
    // The game's own side of it: the mode script shows "X used ..." and plays the announcer for everyone, as for a
    // player's Burst, and runs its effects and its end (lab word nogameburst: the plugin's side alone).
    const bool game = kGameStreak[(int)kit.burst] && !LabOption("nogameburst") && BridgeUseStreak(thread, member.slot, kGameStreak[(int)kit.burst], level);
    if (game) ++g.tk.gameBursts;
    if (game && LabOption("burstshot") && g.dm.burstShots < 6) g.dm.burstShotAt = now + 700;
    Log("squad: %s uses %s, level %d (%.1f adrenaline left; %d other(s) touched; %s)", member.name, kind.name, level, kit.adrenaline, touched,
        game ? "the game plays it too" : "the plugin's alone");
    {
        char text[48];
        snprintf(text, sizeof text, "used the Burst %s, level %d", kind.name, level);
        SpecEvent(member, text);
    }
    char text[48];
    snprintf(text, sizeof text, "%s!", kind.name);
    BanterCallout(member.slot, text, teams && !g.deathmatch, now);
}

// Whether a team mate of the bot is badly hurt near it.
bool MateHurtNear(void* thread, const Member& member, const Spot& here, float within) {
    const int team = TeamOf(member.slot);
    if (team < 0 || (g.openSeason && team == 0)) return false;
    for (uint32_t slot = 0; slot < kSlots; ++slot) {
        if (slot == member.slot || TeamOf(slot) != team) continue;
        const uint32_t body = BridgeSlotHandle(slot);
        if (!body || !Living(thread, body)) continue;
        const int health = Call(thread, kGetPedHealth, body).Int();
        if (health > 0 && Well(health) < 0.5f && Between(Where(thread, body), here) <= within) return true;
    }
    return false;
}

// After the bot has chosen whom to fight: ends a Burst that has run its time, and plays its own when the moment is
// right and it has the adrenaline for it.
void ToolkitBurst(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t target, unsigned long now) {
    Kit& kit = member.tk;
    if (target == kSlots) {
        if (!kit.noTargetSince) kit.noTargetSince = now;
    } else {
        kit.noTargetSince = 0;
    }
    if (kit.active != Burst::None && now >= kit.activeUntil) EndBurst(thread, member, handle);
    if (kit.burst == Burst::None || kit.adrenaline < 1.0f || kit.active != Burst::None || member.special || g.runAndStun || !BurstsOn()) return;
    if (kit.lastBurstAt && now - kit.lastBurstAt < kBurstEveryMs) return;
    const float well = Well(member.health);
    const bool fight = target != kSlots && member.lastClear;
    // (A Burst that helps it shoot, only in a gunfight under way: its fight leg running, the opponent within its gun's
    // reach. Blind review 21, r515c: Trigger Happy with nobody in view and then no shot (Calla 5:51.6, 7:03.8; Vega
    // 2:48). Lab word oldburst: any opponent in its line of sight.)
    const bool shooting = fight && (LabOption("oldburst") || (member.mi.leg != kLegNone && member.lastDistance <= member.weapon->range) ||
                                         (member.st.fight && member.lastDistance <= member.weapon->range));
    bool wants = false, urgent = false;
    switch (kit.burst) {
        case Burst::BulletTime:
            // (For the bot's own good in the fight it is in, whoever that is against: owner 2026-12-09, "the bursts ...
            // should be for the benefit of AI, solely". It was kept for the human before.)
            wants = shooting && member.lastDistance <= member.weapon->shootWithin * 1.5f;
            urgent = wants && (well < 0.4f || member.foesSeen >= 2);
            break;
        case Burst::Paranoia: wants = fight && member.foesSeen >= 2; break;
        case Burst::Sneaky:
            wants = member.backOffUntil || (target != kSlots && !member.lastClear && member.lastDistance > 15.0f) ||
                    (target == kSlots && now - kit.noTargetSince > 3000);
            urgent = member.backOffUntil != 0;
            break;
        case Burst::BigDog:
            wants = well < 0.5f || MateHurtNear(thread, member, here, kBigDogNear);
            urgent = well < 0.3f;
            break;
        case Burst::TriggerHappy:
            wants = shooting;
            urgent = shooting && member.foesSeen >= 2;
            break;
        case Burst::Intuition: wants = target == kSlots && now - kit.noTargetSince > 5000; break;
        case Burst::WeaponDealer: wants = shooting; break;
        case Burst::DoubleDealer: wants = target != kSlots && member.lastDistance <= kDoubleDealerNear; break;
        case Burst::FreshBlood: urgent = wants = fight && well < 0.4f; break;
        case Burst::Unstoppable:
            wants = fight && (well < 0.6f || member.foesSeen >= 2);
            urgent = fight && well < 0.35f;
            break;
        default: break;
    }
    if (!wants) return;
    const int have = (int)kit.adrenaline, level = std::min(have, kit.burstLevels);
    if (!urgent && have < std::min(kBurstPatience[member.skill - kSkills], kit.burstLevels)) return;
    StartBurst(thread, member, handle, here, level, now);
}

// ---- What others' Bursts and the human's bullet time do, read by the bot's own decisions ------------------------

uint32_t ToolkitSure(const Member& member, uint32_t target, unsigned long now) {
    const Kit& kit = member.tk;
    if (now < kit.slowUntil || (target == 0 && now < g.tk.humanDodgeUntil)) return 0;
    int sure = (int)kFire[member.skill - kSkills].sure + kit.sureBonus;
    if (g.tk.aim == 0) sure += 6;
    else if (g.tk.aim > 0) sure = sure * 4 / 5;
    if (now < kit.sureUntil) sure += 25;
    return (uint32_t)std::max(0, std::min(100, sure));
}

// Surprised (the opponent turned up more than kSurpriseOff degrees away from where it faces and looks): its skill's
// reaction takes this much longer (the rework plan's skill table).
const float kSurpriseOff = 60.0f;
const float kSurprisedTimes[] = {1.6f, 1.5f, 1.4f, 1.35f, 1.3f, 1.2f};
static_assert(sizeof kSurprisedTimes / sizeof kSurprisedTimes[0] == kSkillCount, "surprise per skill");
// 1.2.0's reactions, the same surprised or not (the classic brain, or lab word oldreact).
const unsigned long kOldReactMs[] = {900, 700, 500, 380, 260, 200};
static_assert(sizeof kOldReactMs / sizeof kOldReactMs[0] == kSkillCount, "1.2.0's reaction per skill");
unsigned long ToolkitReactMs(const Member& member, bool surprised, unsigned long now) {
    const int skill = (int)(member.skill - kSkills);
    long ms = Classic("oldreact") ? (long)kOldReactMs[skill] : (long)((float)member.skill->reactMs * (surprised ? kSurprisedTimes[skill] : 1.0f));
    ms += (long)member.traits->slow;
    if (g.tk.aim == 0) ms -= ms * 15 / 100;
    else if (g.tk.aim > 0) ms += 60;
    if (now < member.tk.slowUntil) ms += 500;
    return ms < 0 ? 0 : (unsigned long)ms;
}

unsigned long ToolkitBurstMs(const Member& member) { return (unsigned long)((float)member.skill->burstMs * member.tk.burstTimes); }

unsigned long ToolkitPauseMs(const Member& member, unsigned long now) {
    float times = member.tk.pauseTimes;
    if (now < member.tk.slowUntil) times *= 2.0f;
    if (now < member.tk.dealerUntil) times *= 0.7f;
    return (unsigned long)((float)member.skill->pauseMs * times);
}

bool ToolkitParanoid(const Member& member, unsigned long now) { return now < member.tk.paranoidUntil; }
bool ToolkitIntuition(const Member& member, unsigned long now) { return now < member.tk.intuitionUntil; }

// Whether a bot does not see the bot in `slot` for its Sneaky: it does not, unless that one is close or shooting.
// (Not past one who fires: a bot's bullets are the plugin's own, which the game's IS_PED_SHOOTING never sees, so a
// bot on Sneaky shot a bot six times from 27 m and was never noticed: review 16, r457c, Vega 3:59-4:03. Its shots
// count as the game's would, FiredWithin. Lab word sneakyshots: as before.)
const unsigned long kSneakyShotShowsMs = 1500;
bool ToolkitSneakedPast(void* thread, const Member& looker, uint32_t slot, uint32_t handle, float distance, unsigned long now) {
    const Member* them = MemberIn(slot);
    if (!them || now >= them->tk.sneakyUntil || (looker.tk.items & kItemIdCard) || distance <= kSneakyNear) return false;
    if (!LabOption("sneakyshots") && FiredWithin(slot, kSneakyShotShowsMs, now)) return false;
    return !Call(thread, kIsPedShooting, handle).Bool();
}

// How far the bot hears shots of the player in `slot`.
float ToolkitHears(const Member& member, uint32_t slot) {
    const Member* them = MemberIn(slot);
    return kHearWithin * (member.tk.items & kItemListener ? 1.5f : 1.0f) * (them && them->tk.suppressed ? 0.5f : 1.0f);
}

// Smoke: nobody sees through a cloud a bot dropped. (Review 13, r434c: a cloud counted 15 s and 4 m wide, but the
// game's smoke was thin after about 9 s and the dropper stood beside it on a rubble heap in plain view; Rook aimed
// at him 3 to 5 m off for 12 s, "line blocked", and was killed without a shot. Lab word oldsmoke: as before.)
const float kCloudWide = 2.5f, kCloudOldWide = 4.0f;
const unsigned long kCloudMs = 9000, kCloudOldMs = 15000;
bool ToolkitSmokeBetween(const Spot& a, const Spot& b, unsigned long now) {
    const bool old = LabOption("oldsmoke");
    const float wide = old ? kCloudOldWide : kCloudWide;
    for (const KitMatch::Cloud& cloud : g.tk.clouds) {
        const unsigned long shorter = old ? 0ul : kCloudOldMs - kCloudMs;  // (added to now: no wrap below an unset 0)
        if (now + shorter < cloud.until && OffLine(cloud.at, a, b) <= wide && std::fabs(cloud.at.z - (a.z + b.z) / 2) <= 3.0f) return true;
    }
    return false;
}

void ToolkitCloud(const Spot& at, unsigned long now) {
    int oldest = 0;
    for (int i = 1; i < (int)(sizeof g.tk.clouds / sizeof g.tk.clouds[0]); ++i) {
        if (g.tk.clouds[i].until < g.tk.clouds[oldest].until) oldest = i;
    }
    g.tk.clouds[oldest] = {at, now + kCloudOldMs};  // (ToolkitSmokeBetween counts it shorter)
}

// A bot that backs off with a smoke grenade drops it where it stands.
void ToolkitSmoke(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    if (member.grenades <= 0 || member.tk.grenade != kSmokeGrenade || !SettingsNow().grenades || LabOption("nogrenades")) return;
    if (!Call(thread, kHasWeaponLoaded, kSmokeGrenade).Bool()) return;
    Call(thread, kSpawnGrenade, handle, kSmokeGrenade, here.x, here.y, here.z + kThrowOver, 0.5f);
    --member.grenades;
    ++g.tk.smokes;
    ToolkitCloud(here, now);
    Log("squad: %s drops smoke as it backs off", member.name);
}

// A player who has stood within a few metres of one place for a while is camping (gas and fire are for them).
const float kCampRoom = 3.0f;
const unsigned long kCampMs = 6000;
bool ToolkitCamper(uint32_t slot, unsigned long now) {
    return slot < kSlots && g.tk.still[slot].since && now - g.tk.still[slot].since >= kCampMs;
}

// ---- Grenades of other kinds, and a throw by the bot's own hand --------------------------------------------------

struct GrenadeKind {
    uint32_t hash;
    const char* name;
    int rank;
};
const GrenadeKind kGrenadeKinds[] = {{kGrenade, "frag", 1},           {kSmokeGrenade, "smoke", 6}, {kFlashGrenade, "flash", 10},
                                     {kFireGrenade, "incendiary", 14}, {kGasGrenade, "tear gas", 20},  {kBetty, "proximity mine", 1}};
uint32_t GrenadeModel(void* thread, uint32_t kind);  // (flight.inc)

const char* GrenadeName(uint32_t hash) {
    for (const GrenadeKind& kind : kGrenadeKinds) {
        if (kind.hash == hash) return kind.name;
    }
    return "grenade";
}

// The kind of grenade a new life carries: what its persona likes, as far as its rank goes.
uint32_t GrenadeFor(const Member& member) {
    if (LabOption("betty")) return kBetty;
    if (LabOption("fragonly")) return kGrenade;
    uint32_t kind = kGrenade;
    switch (TasteOf(member)) {
        case Persona::Grenadier: kind = kFireGrenade; break;
        case Persona::Flanker: case Persona::Rusher: kind = kFlashGrenade; break;
        case Persona::Marksman: case Persona::Anchor: kind = Dice(2) ? kSmokeGrenade : kGrenade; break;
        case Persona::Scavenger: kind = kGasGrenade; break;
        default: {
            static const uint32_t kOthers[] = {kSmokeGrenade, kFlashGrenade, kFireGrenade, kGasGrenade};
            if (!Dice(4)) kind = kOthers[Dice(4)];
        }
    }
    const int level = LevelOf(member.skill, member.name);
    for (const GrenadeKind& one : kGrenadeKinds) {
        if (one.hash == kind && level < one.rank && !LabOption("anyrank")) kind = kGrenade;
    }
    return kind;
}

// ---- Rolls, the grab finisher, firing from a crouch ---------------------------------------------------------

// A bot of the second skill up that is hit from some way off by the opponent it fights, while it faces them, sometimes
// rolls to a side out of their line of fire: now and then, as a player caught in the open does, and never on a whim.
// (Before 2026-12-04 a bot also rolled unprompted, by dice, and after every hit with up to 45 in a hundred, as often as
// every 4 s: "they roll a bit too often", the owner. A roll is the answer to being shot at now, and costs its shots.)
const int kRollChance[] = {0, 8, 12, 16, 20, 24};  // in a hundred, each thought just after such a hit
static_assert(sizeof kRollChance / sizeof kRollChance[0] == kSkillCount, "roll chance per skill");
const float kRollFrom = 6.0f, kRollTo = 25.0f, kRollStep = 2.5f, kRollMoved = 1.2f;
const unsigned long kRollEveryMs = 10000, kRollTakesMs = 1100, kRollLookMs = 1200;
const int kRollsToJudge = 4;

void ToolkitStand(void* thread, Member& member, uint32_t handle) {
    if (!member.tk.crouched) return;
    member.tk.crouched = false;
    member.tk.crouchAskAt = 0;
    if (!member.ducked) Call(thread, kSetPedDucking, handle, 0);
}

// ---- Rolls, the story's gunmen's way ----
// The story streams its gunmen's dodge animations with each level (NPC_PSTL_DODGE for a pistol or a small gun,
// NPC_RIFLE_DODGE for the long ones), among them the evasive roll to either side. Multiplayer never loads them, which
// is why the game's roll command only made a bot drift. The plugin asks for both once a match and plays the roll
// itself. A bot faces its opponent first, so "left" is its own left. Tried in the lab (r250): the roll plays once
// (flag 32), takes about 3 s and carries the bot about 1.6 m, most of it in the first 1.5 s; the dictionaries' other
// clips (the aimed evade steps, the flinches) barely move a bot, so they are not used.
const char* const kAnimDicts[kAnimDictCount] = {"NPC_PSTL_DODGE", "NPC_RIFLE_DODGE", "MPED_GRENADE_CORE", "MPED_PSTL_CORE", "MPED_RIFLE_CORE", "GETUPS_PSTL", "GETUPS_RIFLE",
                                                "MPED_DFLT_CORE", "MPED_DFLT_COVER", "MPED_RIFLE_COVER"};
const char* const kRollKit[] = {"pstl", "rifle"};  // (in the roll clips' names, for kAnimPistolRoll and kAnimRifleRoll)
// (The clip's last 1.5 s are the gunman getting his bearings on the spot: blind review 1 saw every roll end in 1 to 4 s
// of standing still. The bot's next order takes over after kAnimRollTakesMs, when the roll's ground is covered.)
const unsigned long kAnimAskEveryMs = 1000, kAnimRollTakesMs = 1500, kAnimRollLookMs = 1600;
const int kAnimAsksMost = 30;
const int kAnimOnce = 32;           // TASK_PLAY_ANIM's flags: once, the whole body, the clip's own movement
const float kAnimRollMoved = 0.8f;  // (a roll that ends against a wall still counts as one)

// Asks for the dictionaries until the game has them (each look also asks again, as the story does).
void AnimDicts(void* thread, unsigned long now) {
    KitMatch& tk = g.tk;
    if (tk.animAsksOver || now - tk.animAskAt < kAnimAskEveryMs || LabOption("noanims")) return;
    tk.animAskAt = now;
    bool all = true;
    for (int i = 0; i < kAnimDictCount; ++i) {
        if (tk.animReady[i]) continue;
        const uint32_t name = ScriptText(kAnimDicts[i]);
        if (!name) {
            tk.animAsksOver = true;  // (no texts for the game's commands: nothing can be asked for)
            return;
        }
        Call(thread, kRequestAnimDict, name, 0);
        tk.animReady[i] = Call(thread, kHasAnimDictLoaded, name, 0).Bool();
        all = all && tk.animReady[i];
    }
    ++tk.animAsks;
    if (all) {
        tk.animAsksOver = true;
        Log("squad: the gunmen's roll and the players' throw, shootdodge, vault and cover animations are loaded (asked %d time(s)); bots roll, throw, dive, vault and take cover with them", tk.animAsks);
    } else if (tk.animAsks >= kAnimAsksMost) {
        tk.animAsksOver = true;
        char missing[160] = "";
        size_t used = 0;
        for (int i = 0; i < kAnimDictCount; ++i) {
            if (!tk.animReady[i]) used += (size_t)snprintf(missing + used, sizeof missing - used, "%s%s", used ? ", " : "", kAnimDicts[i]);
        }
        Log("squad: the game did not load every animation (missing: %s); bots do without what needs them", missing);
    }
}

bool PlayAnim(void* thread, uint32_t handle, AnimDict dict, const char* clip) {
    const uint32_t dictText = ScriptText(kAnimDicts[dict]), clipText = ScriptText(clip);
    return dictText && clipText && Call(thread, kTaskPlayAnim, handle, dictText, clipText, 8.0f, -8.0f, -1, kAnimOnce).ok;
}

// A pistol or a small gun: one hand free for the "sidearm" throw, and the gunmen's pistol roll.
bool Sidearm(const Member& member) {
    const int kit = KitOf(*member.weapon);
    return kit == kPistol || kit == kSmg;
}

// The players' own throw: the multiplayer bodies' grenade animations played on the bot, which faces the place already
// (ThrowGrenade waits for that: never a turn at once), gun still in hand for a pistol or a small gun (the "sidearm"
// throws). The grenade is made where it lands once the arm has come down and the flight is over. Gives how long until the grenade leaves the hand, 0 when the animation could not
// play (the bot then throws the plugin's old way). Tried in the lab (r250): the short throw takes about 1.35 s.
const unsigned long kThrowAnimMs = 1350, kThrowReleaseMs = 650;
const float kThrowLongFrom = 18.0f;
unsigned long ToolkitThrowAnim(void* thread, Member& member, uint32_t handle, uint32_t targetHandle, unsigned long now) {
    if (!g.tk.animReady[kAnimThrow] || LabOption("nothrowanim") || member.special || member.tk.grenade == kBetty) return 0;
    char clip[56];
    snprintf(clip, sizeof clip, "mped_grenade_fwd_throw_%s%s", member.lastDistance >= kThrowLongFrom ? "long" : "short", Sidearm(member) ? "_sidearm" : "");
    if (!PlayAnim(thread, handle, kAnimThrow, clip)) return 0;
    member.tk.throwShootAt = now + kThrowAnimMs;
    member.tk.throwShootWhom = targetHandle;
    ++g.tk.throwsAnim;
    return kThrowReleaseMs;
}

bool RollFrom(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& there, bool byAnim, AnimDict rollDict, const char* why,
              unsigned long now);

bool ToolkitRoll(void* thread, Member& member, uint32_t handle, const Spot& here, uint32_t targetHandle, unsigned long now) {
    Kit& kit = member.tk;
    // With the gunmen's animation when the game has it for the bot's gun (the game's roll command only rolls the way the
    // body faces, toward its opponent, so it is no way out of their line).
    const AnimDict rollDict = Sidearm(member) ? kAnimPistolRoll : kAnimRifleRoll;
    // (Lab word "taskdodge": the game's own dodge command instead, judged the same way, to see whether it moves a bot.)
    const bool taskDodge = LabOption("taskdodge");
    const bool byAnim = !g.tk.rollAnimOff && g.tk.animReady[rollDict] && !LabOption("nododgeanim") && !taskDodge;
    if ((!byAnim && !taskDodge) || LabOption("noroll") || member.special || g.runAndStun) return false;
    if ((kit.rollAt && now - kit.rollAt < kRollEveryMs) || member.hideUntil || member.coverUntil || member.moveUntil) return false;
    // Only just hit, and by the opponent it fights.
    const Mind& mi = member.mi;
    if (kit.drop < 5 || mi.whoHit >= kSlots || now >= mi.whoHitUntil || BridgeSlotHandle(mi.whoHit) != targetHandle) return false;
    if (member.lastDistance < kRollFrom || member.lastDistance > kRollTo || Dice(100) >= (uint32_t)kRollChance[member.skill - kSkills]) return false;
    return RollFrom(thread, member, handle, here, Where(thread, targetHandle), byAnim, rollDict, "hit by them just now", now);
}

// A roll to the side of the line to `there` (the opponent, or where its last one fell), with the clip or the game's
// dodge command.
bool RollFrom(void* thread, Member& member, uint32_t handle, const Spot& here, const Spot& there, bool byAnim, AnimDict rollDict, const char* why,
              unsigned long now) {
    Kit& kit = member.tk;
    float towardX = there.x - here.x, towardY = there.y - here.y;
    const float length = std::sqrt(towardX * towardX + towardY * towardY);
    if (length < 0.5f) return false;
    // The clip rolls to the body's own left or right: so only from a body that faces its opponent (never turned at once).
    if (byAnim && !FacesFor(thread, handle, here, there, g.mi.rollsNotFacing)) return false;
    towardX /= length, towardY /= length;
    const int first = Dice(2) ? 1 : -1;
    Spot to{};
    int side = 0;
    for (const int way : {first, -first}) {
        if (MovePlace(thread, handle, here, towardX, towardY, way, 0.0f, kRollStep, &to)) {
            side = way;
            break;
        }
    }
    if (!side) return false;
    ToolkitStand(thread, member, handle);
    if (byAnim) {
        // (MovePlace's side +1 is the body's left, as it faces its opponent.)
        char clip[48];
        snprintf(clip, sizeof clip, "plge_%s_roll_evasion_%s", kRollKit[rollDict], side > 0 ? "left" : "right");
        if (!PlayAnim(thread, handle, rollDict, clip)) return false;
        ++g.tk.animRolls;
        if (LabOption("rolllog")) Log("squad: %s rolls (%s), %.0f m from its opponent, %s", member.name, clip, length, why);
    } else {
        Call(thread, kSetCanRollDodge, handle, 1);
        Call(thread, kTaskDodge, handle);
        if (LabOption("rolllog")) Log("squad: %s is given the game's dodge command, %.0f m from its opponent", member.name, length);
    }
    kit.rollAt = now;
    kit.rollCheckAt = now + (byAnim ? kAnimRollLookMs : kRollLookMs);
    kit.rollFrom = here;
    kit.rollByAnim = byAnim;
    ++g.tk.rolls;
    LabShowcase(member, kShowRoll, now);
    member.holdUntil = now + (byAnim ? kAnimRollTakesMs : kRollTakesMs), member.holdWhy = "(byAnim ? kAnimRollTakesMs : kRollTakesMs)";
    member.lastOrder = 0;
    return true;
}

// The grab finisher: from right next to an opponent who has their back to it, or who is nearly down, a bot of the
// second skill up (a brawler always) takes them in the game's grab instead of a plain strike.
// Only with the lab word "grapple": the game's grab task started by its command leaves the heading it turns the bot
// to unset (the task held 0xCDCD0001 there), and the game's own turn toward it then never ends. The whole game froze
// that way 4 minutes into the first Gang Wars test (2026-11-30, r215; a grab on a bot that had just come back 1 m
// away). Nothing outside the task can stop that turn, so bots strike plainly.
const float kGrappleWithin = 1.6f, kGrappleWeak = 0.35f;
const unsigned long kGrappleTakesMs = 2000, kGrappleLookMs = 2500;
const int kGrappleHurts = 20, kGrapplesToJudge = 3;
bool ToolkitGrapple(void* thread, Member& member, uint32_t handle, uint32_t target, uint32_t targetHandle, int targetHealth, unsigned long now) {
    Kit& kit = member.tk;
    if (!LabOption("grapple") || g.tk.grappleOff || LabOption("nograpple") || member.special || g.runAndStun || member.lastDistance > kGrappleWithin) return false;
    if (member.skill - kSkills < 1 && TasteOf(member) != Persona::Brawler) return false;
    if (Well(targetHealth) > kGrappleWeak && Call(thread, kIsPedFacingPed, targetHandle, handle, 90.0f).Bool()) return false;
    ToolkitStand(thread, member, handle);
    Log("squad: %s takes the player in slot %u in the game's grab (lab word grapple)", member.name, (unsigned)target);
    Call(thread, kTaskMeleeGrapple, handle, targetHandle, 1);
    kit.grappleAt = now;
    kit.grappleCheckAt = now + kGrappleLookMs;
    kit.grappleWhom = target;
    kit.grappleFrom = targetHealth;
    ++g.tk.grapples;
    member.holdUntil = now + kGrappleTakesMs, member.holdWhy = "kGrappleTakesMs";
    member.lastMelee = member.lastOrder = now;
    return true;
}

// Firing from a crouch: a bot of the third skill up that stands and shoots at an opponent toward the far end of its
// range crouches for it (a marksman and an anchor always, the others now and then); it stands up to move.
const float kCrouchBeyond = 0.7f;
const unsigned long kCrouchLookMs = 700;
const int kCrouchesToJudge = 4;
// Down into a crouch now, whatever its taste (situation 2: steady shots at an opponent that has not noticed it).
void ToolkitCrouchNow(void* thread, Member& member, uint32_t handle, unsigned long now) {
    Kit& kit = member.tk;
    if (kit.crouched || member.ducked || g.tk.crouchOff || LabOption("nocrouch") || member.special) return;
    Call(thread, kSetPedDucking, handle, 1);
    kit.crouched = true;
    kit.crouchAskAt = now + kCrouchLookMs;
    ++g.tk.crouches;
}

void ToolkitCrouch(void* thread, Member& member, uint32_t handle, float standsWithin, unsigned long now) {
    if (member.tk.crouched || member.skill - kSkills < 2 || member.lastDistance <= kCrouchBeyond * standsWithin) return;
    const Persona taste = TasteOf(member);
    if (taste != Persona::Marksman && taste != Persona::Anchor && Dice(2)) return;
    ToolkitCrouchNow(thread, member, handle, now);
}

// ---- The bot's voice ---------------------------------------------------------------------------------------

// The game's "say something" command takes the kind of line as a script text. Its handler hands the work to a
// function that takes a plain text; that function is called here, checked against the code this was written for.
// Which of its yes/no values make a line play is not known: four ways are tried in turn, each judged by the game's
// own "is this body talking" until one plays.
#if defined(_WIN32) && !defined(_WIN64)
using SpeechFn = void(__cdecl*)(uint32_t ped, const char* context, int, int, int, int, int);
#else
using SpeechFn = void (*)(uint32_t, const char*, int, int, int, int, int);
#endif
SpeechFn g_speech = nullptr;
bool g_speechLooked = false;
const int kVoiceWays[][5] = {{0, 0, 0, 0, 0}, {1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {1, 1, 0, 1, 0}};
const int kVoiceWayCount = (int)(sizeof kVoiceWays / sizeof kVoiceWays[0]);
const unsigned long kVoiceLookMs = 300, kVoiceStaleMs = 3000, kSwearEveryMs = 12000;
const int kVoiceTriesPerWay = 2;

SpeechFn SpeechWorker() {
    if (g_speechLooked) return g_speech;
    g_speechLooked = true;
    auto handler = (const uint8_t*)NativeHandler(kPlayPedAmbientSpeech);
    if (handler && CodeIs(handler, "8B 44 24 04 50 68 ? ? ? ? E8 ? ? ? ? 83 C4 08 C3", 19)) {
        uint32_t pushed = 0;  // (the address the handler pushes: relocated with the program)
        memcpy(&pushed, handler + 6, sizeof pushed);
        const uint8_t* worker = (const uint8_t*)(uintptr_t)pushed;
        int32_t rel = 0;
        memcpy(&rel, handler + 11, sizeof rel);
        const uint8_t* unpacker = handler + 15 + rel;
        if (!IsProtectedGameCode(worker) && !IsProtectedGameCode(unpacker) &&
            CodeIs(worker, "8B 44 24 04 85 C0 74 ? 50 E8 ? ? ? ? 83 C4 04 85 C0 74", 20) &&
            CodeIs(unpacker, "83 EC 08 55 56 8B 74 24 18 8B 46 0C 57 8B 38 8D 48 04 8B 06 50 E8", 22)) {
            g_speech = (SpeechFn)worker;
        }
    }
    if (!g_speech) Log("squad: the game's speech command does not look as expected; bots stay silent");
    return g_speech;
}

bool VoiceOn() { return SettingsNow().taunts && !LabOption("notaunt") && !g.tk.speechOff; }

// A line of this kind, a moment from now.
void Voice(Member& member, const char* context, unsigned long due) {
    if (!VoiceOn() || member.tk.voice) return;
    member.tk.voice = context;
    member.tk.voiceAt = due;
}

void Speak(void* thread, Member& member, uint32_t handle, const char* context, unsigned long now) {
    SpeechFn speak = SpeechWorker();
    if (!speak) {
        g.tk.speechOff = true;
        return;
    }
    if (Call(thread, kIsAmbientSpeechPlaying, handle).Bool()) return;  // (already talking)
    const int* way = kVoiceWays[g.tk.voiceVariant];
    speak(handle, context, way[0], way[1], way[2], way[3], way[4]);
    ++g.tk.voices;
    member.tk.voiceCheckAt = now + kVoiceLookMs;
    if (LabOption("voicelog")) Log("squad: %s says %s (way %d)", member.name, context, g.tk.voiceVariant);
}

// After a kill, as players do now and then: a roll off the spot it fired from, when another opponent is in its sight
// (who saw where the shots came from); the stronger, the more often. Blind review 1 (r389c): all 5 rolls of the match
// came right after a kill with nobody else about, which no player does (it was 15 to 45 in a hundred kills, always).
const int kKillRollChance[] = {0, 5, 8, 12, 15, 18};  // in a hundred kills with another opponent in sight
static_assert(sizeof kKillRollChance / sizeof kKillRollChance[0] == kSkillCount, "roll after a kill per skill");
const unsigned long kKillRollAfterMs = 250, kKillRollLateMs = 1500;

bool ToolkitKillRoll(void* thread, Member& member, uint32_t handle, const Spot& here, unsigned long now) {
    Kit& kit = member.tk;
    if (!kit.killRollDue || now < kit.killRollDue) return false;
    const bool late = now - kit.killRollDue > kKillRollLateMs;
    kit.killRollDue = 0;
    const AnimDict rollDict = Sidearm(member) ? kAnimPistolRoll : kAnimRifleRoll;
    const bool byAnim = !g.tk.rollAnimOff && g.tk.animReady[rollDict] && !LabOption("nododgeanim");
    if (late || !byAnim || member.special || g.runAndStun || member.hurt || member.hideUntil || member.coverUntil || member.tk.crouched || member.ducked) return false;
    if (!FacesFor(thread, handle, here, kit.killRollFrom, g.mi.rollsNotFacing)) return false;
    if (!RollFrom(thread, member, handle, here, kit.killRollFrom, byAnim, rollDict, "after its kill", now)) return false;
    ++g.tk.killRolls;
    return true;
}

// After a kill: adrenaline, and a word.
void ToolkitKill(void* thread, Member& winner, const Spot* fell, unsigned long now) {
    ToolkitAdrenaline(winner, kAdrenalineKill);
    if (fell && !LabOption("nokillroll") && winner.step == Step::Fighting && !winner.hurt && (!winner.tk.rollAt || now - winner.tk.rollAt >= kRollEveryMs / 2)) {
        const float far = Between(*fell, winner.at);
        if (winner.foesSeen > 1 && far >= kRollFrom / 2 && far <= kRollTo + 10.0f && Dice(100) < (uint32_t)kKillRollChance[winner.skill - kSkills])
            winner.tk.killRollDue = winner.thinkAt = now + kKillRollAfterMs + Dice(300), winner.tk.killRollFrom = *fell;
    }
    if (winner.step != Step::Fighting || winner.hurt || winner.foesSeen > 1) return;
    const bool salty = Salty();
    const int team = TeamOf(winner.slot);
    bool saved = false;
    for (uint32_t slot = 0; slot < kSlots && team >= 0 && !(g.openSeason && team == 0) && !saved; ++slot) {
        if (slot == winner.slot || TeamOf(slot) != team) continue;
        const uint32_t body = BridgeSlotHandle(slot);
        if (!body || !Living(thread, body)) continue;
        const int health = Call(thread, kGetPedHealth, body).Int();
        saved = health > 0 && Well(health) < 0.5f && Between(Where(thread, body), winner.at) <= 10.0f;
    }
    const unsigned long due = now + 600 + Dice(800);
    if (saved) Voice(winner, salty ? "SAVED_A_TEAMMATE" : "SAVED_A_TEAMMATE_NEUTRAL", due);
    else if (Dice(100) < 60) Voice(winner, salty ? "TAUNT_ENEMY" : "TAUNT_ENEMY_NEUTRAL", due);
    // (salty) Over a fallen opponent close by: down and up a few times.
    if (salty && fell && SettingsNow().taunts && !LabOption("notaunt") && Between(*fell, winner.at) <= 4.0f && !winner.tk.crouched && !winner.ducked &&
        Dice(100) < 35) {
        winner.tk.duckTaunt = 4;
        winner.tk.duckTauntAt = now + 500;
        ++g.tk.duckTaunts;
    }
}

// A bot went down: a player keeps the full segments of adrenaline through a death, and nothing it was playing goes on.
void ToolkitDown(Member& member) {
    member.tk.adrenaline = std::floor(member.tk.adrenaline);
    member.tk.active = Burst::None;
    member.tk.happyGun = member.tk.happyRounds = false;
    member.tk.ownWeapon = nullptr;
}

// A new body: a fresh toolkit for the life (the adrenaline and the Burst stay for the match), and its grenade's kind.
void ToolkitNewBody(void* thread, Member& member, unsigned long now) {
    Kit& kit = member.tk;
    const float adrenaline = kit.adrenaline;
    const Burst burst = kit.burst;
    const int levels = kit.burstLevels;
    const unsigned long lastBurstAt = kit.lastBurstAt;
    kit = Kit{};
    kit.adrenaline = adrenaline, kit.burst = burst, kit.burstLevels = levels, kit.lastBurstAt = lastBurstAt;
    kit.noTargetSince = now;
    kit.grenade = member.grenades > 0 ? GrenadeFor(member) : kGrenade;
    if (kit.grenade != kGrenade) Call(thread, kRequestWeapon, kit.grenade);
    if (member.grenades > 0) GrenadeModel(thread, kit.grenade);  // (asked for now, to be there for the throw: flight.inc)
}

// Each think, before anything else is decided: what is due from the last few (the gun up after a throw, the looks at
// whether a roll, a grab, a crouch or a line worked, a duck taunt, the end of others' effects on it).
void ToolkitEarly(void* thread, Member& member, uint32_t handle, unsigned long now) {
    Kit& kit = member.tk;
    kit.drop = kit.lastHealth > 0 && member.health > 0 ? kit.lastHealth - member.health : 0;
    kit.lastHealth = member.health;
    if (kit.throwShootAt && now >= kit.throwShootAt) {
        kit.throwShootAt = 0;
        if (now + 200 < member.holdUntil && Living(thread, kit.throwShootWhom)) {
            Call(thread, kTaskShootAtPed, handle, kit.throwShootWhom, (int)(member.holdUntil - now), kFiringPattern, 1, 0, 0);
        }
    }
    if (kit.slowRate && now >= kit.slowUntil) {
        kit.slowRate = false;
        Call(thread, kSetPedShootRate, handle, ShootRateOf(member));
    }
    if (kit.paranoidUntil && now >= kit.paranoidUntil) {
        kit.paranoidUntil = 0;
        Paranoid(thread, member, handle, false);
    }
    if (kit.rollCheckAt && now >= kit.rollCheckAt) {
        kit.rollCheckAt = 0;
        const float moved = BetweenFlat(Where(thread, handle), kit.rollFrom);
        const int how = kit.rollByAnim ? 1 : 0;
        ++g.tk.rollsJudged[how];
        if (moved >= (kit.rollByAnim ? kAnimRollMoved : kRollMoved)) ++g.tk.rollsMoved[how];
        if (LabOption("rolllog") || g.tk.rollsJudged[0] + g.tk.rollsJudged[1] <= 2) {
            Log("squad: %s rolled %.1f m%s", member.name, moved, kit.rollByAnim ? " (the gunmen's roll)" : "");
        }
        // (The gunmen's roll is given up for the match when it moves fewer than half of the first few bots; the game's
        // dodge command, lab word taskdodge, is only judged.)
        if (kit.rollByAnim && !g.tk.rollAnimOff && g.tk.rollsJudged[how] >= kRollsToJudge && g.tk.rollsMoved[how] * 2 < kRollsToJudge) {
            g.tk.rollAnimOff = true;
            Log("squad: the gunmen's roll moved %d of %d bots; bots do not roll in this match", g.tk.rollsMoved[how], g.tk.rollsJudged[how]);
        }
    }
    if (kit.grappleCheckAt && now >= kit.grappleCheckAt) {
        kit.grappleCheckAt = 0;
        const uint32_t body = BridgeSlotHandle(kit.grappleWhom);
        const bool there = body && Call(thread, kDoesPedExist, body).Bool();
        const int health = there ? Call(thread, kGetPedHealth, body).Int() : 0;
        const bool hurt = !there || health <= 0 || Call(thread, kIsPedDead, body).Bool() || health <= kit.grappleFrom - kGrappleHurts;
        if (hurt) ++g.tk.grapplesHurt;
        else ++g.tk.grapplesMissed;
        if (g.tk.grapples <= 3) Log("squad: %s's grab %s the player in slot %u (health %d to %d)", member.name, hurt ? "hurt" : "did nothing to", (unsigned)kit.grappleWhom,
                                    kit.grappleFrom, health);
        if (!g.tk.grappleOff && g.tk.grapplesMissed >= kGrapplesToJudge && !g.tk.grapplesHurt) {
            g.tk.grappleOff = true;
            Log("squad: none of %d grabs hurt anybody; bots strike plainly in this match", g.tk.grapplesMissed);
        }
    }
    if (kit.crouchAskAt && now >= kit.crouchAskAt) {
        kit.crouchAskAt = 0;
        if (Call(thread, kIsPedDucking, handle).Bool()) ++g.tk.crouchesSeen;
        if (!g.tk.crouchOff && g.tk.crouches >= kCrouchesToJudge && !g.tk.crouchesSeen) {
            g.tk.crouchOff = true;
            Log("squad: the game showed none of %d bots crouching to fire; they stand in this match", g.tk.crouches);
            ToolkitStand(thread, member, handle);
        }
    }
    if (kit.voiceCheckAt && now >= kit.voiceCheckAt) {
        kit.voiceCheckAt = 0;
        if (Call(thread, kIsAmbientSpeechPlaying, handle).Bool()) {
            ++g.tk.voicesPlayed;
            if (!g.tk.voiceKnown) g.tk.voiceKnown = true, Log("squad: a bot's voice plays (way %d)", g.tk.voiceVariant);
        } else if (!g.tk.voiceKnown && ++g.tk.voiceTries >= kVoiceTriesPerWay) {
            g.tk.voiceTries = 0;
            if (++g.tk.voiceVariant >= kVoiceWayCount) {
                g.tk.voiceVariant = 0;
                g.tk.speechOff = true;
                Log("squad: no way of asking for a line made a bot's voice play; bots stay silent in this match");
            }
        }
    }
    if (kit.drop >= 40 && Salty() && (!kit.swearAt || now - kit.swearAt >= kSwearEveryMs) && Dice(100) < 25) {
        kit.swearAt = now;
        Voice(member, "GENERAL_SWEAR_CMBT", now + 200);
    }
    if (kit.voice && now >= kit.voiceAt) {
        const char* context = kit.voice;
        kit.voice = nullptr;
        if (now - kit.voiceAt < kVoiceStaleMs && VoiceOn()) Speak(thread, member, handle, context, now);
    }
    if (kit.duckTaunt > 0 && now >= kit.duckTauntAt) {
        if (member.target != kSlots && member.lastClear) {
            kit.duckTaunt = 0;
            if (!member.ducked) Call(thread, kSetPedDucking, handle, 0);
        } else {
            Call(thread, kSetPedDucking, handle, kit.duckTaunt % 2 == 0 ? 1 : 0);
            --kit.duckTaunt;
            kit.duckTauntAt = now + 350;
        }
    }
}

// Every 250 ms in a match: the human's bullet time and shootdodge, and where each player has stood since when.
const unsigned long kToolkitLookMs = 250, kHumanSlowsMs = 400, kHumanDodgeMs = 600;
// The game's time scale back to normal after a bot's Bullet Time on the human (or always, `force`).
void ToolkitSlowMotionOff(void* thread, bool force, const char* why) {
    if (!g.tk.slowMotionUntil && !force) return;
    g.tk.slowMotionUntil = 0;
    if (g.tk.nativeSlow || force) Call(thread, kDeactivateBulletTime, 0, 0);
    g.tk.nativeSlow = g.tk.filmSlow = false;
    Call(thread, kSetTimeScale, 1.0f);
    const CommandResult scale = Call(thread, kGetTimeScale);
    if (LabOption("burstlog") || force) Log("squad: the game's time back to normal (%s; the game says %.2f)", why, scale.ok ? scale.Float() : -1.0f);
}

// Lab words fastclock2 .. fastclock5 (the faster test loop; owner 2026-12-12 "lets aim for 5x"): from the match's
// start the game's timers and the plugin's run at that many times real time (fastclock.cpp, Cheat Engine's way). The
// word fastclockramp steps through 2, 3, 4 and 5 times, kFastRampStepMs of real time each. A line at each step says the
// rate; perf's lines every 10 s say the frame rate and "the game's clock ran N times real time" (the game's own time
// steps against real time, counted twice a frame: 2.00 at real time), so they show where the game stops keeping up.
// (t003/t004, 2026-12-12: SET_TIME_SCALE 2.0 was set back by the game every other frame, its clock as before.)
const double kFastRampStepMs = 40000;
struct FastClock {
    int asked = -2;  // the rate the lab asked for: 2 to 5 times, -1 the ramp, 0 none (-2: not looked yet)
    double from = 0;  // real ms (perf's clock stays real) when the match began
    int times = 1;
} g_fastClock;
int FastClockAsked() {
    if (LabOption("fastclockramp")) return -1;
    for (int times = 5; times >= 2; --times) {
        char word[16];
        snprintf(word, sizeof word, "fastclock%d", times);
        if (LabOption(word)) return times;
    }
    return 0;
}
void LabFastClock() {
    FastClock& c = g_fastClock;
    if (c.asked == -2) c.asked = FastClockAsked();
    if (!c.asked || c.times == 5 || c.times == c.asked) return;
    const double real = PerfMs(PerfNow());
    if (!c.from) c.from = real;
    const int times = c.asked > 0 ? c.asked : std::min(5, 2 + (int)((real - c.from) / kFastRampStepMs));
    if (times == c.times) return;
    if (!FastClockRate(times)) {
        c.asked = 0;
        Log("lab: fastclock: the game's timers could not be answered; the match runs at real time");
        return;
    }
    c.times = times;
    Log("lab: fastclock: the game's timers run at %d times real time from %.1f s of real time into the match%s", times, (real - c.from) / 1000.0,
        c.asked < 0 ? " (the ramp: 2, 3, 4, 5 times)" : "");
}

void ToolkitMatchTick(void* thread, uint32_t player, unsigned long now) {
    if (g.tk.slowMotionUntil && (now >= g.tk.slowMotionUntil || (!g.tk.filmSlow && (!player || !Living(thread, player))))) {
        ToolkitSlowMotionOff(thread, false, "the Bullet Time is over");
    }
    // (The game sets its time scale back every other frame in a match (t003/t004): the film's slow motion is set again
    // each frame while it runs.)
    if (g.tk.filmSlow && g.tk.slowMotionUntil) Call(thread, kSetTimeScale, kSlowMotionScale);
    BulletTimeOnFilm(thread, now);
    if (now - g.tk.lastLook < kToolkitLookMs) return;
    g.tk.lastLook = now;
    if (!g.tk.probesSet) {
        // Lab probes, once a match: the game's own fighters' throw through their action tree ("aithrow"), and the
        // game's dodge for everybody ("taskdodge", with ToolkitRoll).
        g.tk.probesSet = true;
        if (LabOption("aithrow")) {
            Call(thread, kSetAiProjectileThrowEnabled, 1);
            Call(thread, kSetAiProjectileThrowUseActionTree, 1);
            Log("squad: lab: the game's own fighters' throw is switched on, through its action tree");
        }
        if (LabOption("taskdodge")) {
            Call(thread, kSetPedGlobalPercentDodgeChance, 100);
            Log("squad: lab: bots roll with the game's dodge command, dodge chance 100");
        }
    }
    AnimDicts(thread, now);
    if (player && Living(thread, player)) {
        const int id = Call(thread, kGetPlayerId).Int();
        const bool slow = Call(thread, kGetIsPlayerInBulletTime, id).Bool();
        if (slow != g.tk.humanSlow) {
            g.tk.humanSlow = slow;
            if (slow && LabOption("burstlog")) Log("squad: the human is in bullet time");
        }
        if (Call(thread, kGetIsPlayerShootDodging, id).Bool()) g.tk.humanDodgeUntil = now + kHumanDodgeMs;
        for (int i = 0; i < g.count && !g.tk.slowMotionUntil; ++i) {
            Member& member = g.members[i];
            LabBot labBot(member.slot);
            if (member.tk.active != Burst::BulletTime || member.tk.btOnHuman || member.step != Step::Fighting || member.hurt) continue;
            const uint32_t body = BridgeSlotHandle(member.slot);
            if (body && Living(thread, body)) BulletTimeOnHuman(thread, member, body, member.at, now);
        }
        // (A bullet time the bots' own Burst put on the human is not the human's.)
        if (slow && !g.tk.nativeSlow && !LabOption("noslow")) {
            const Spot human = Where(thread, player);
            for (int i = 0; i < g.count; ++i) {
                Member& member = g.members[i];
                LabBot labBot(member.slot);
                if (member.step != Step::Fighting || member.hurt || !Against(member, 0) || Between(member.at, human) > kBulletTimeReach) continue;
                const uint32_t body = BridgeSlotHandle(member.slot);
                if (Call(thread, kHasPedClearLosToPed, player, body).Bool()) Slow(thread, member, body, now + kHumanSlowsMs);
            }
        }
    }
    for (uint32_t slot = 0; slot < kSlots; ++slot) {
        SlotInfo info;
        KitMatch::Still& still = g.tk.still[slot];
        const uint32_t body = BridgeSlot(slot, &info) && info.active && info.alive && info.joinState == 0 ? BridgeSlotHandle(slot) : 0;
        if (!body || !Living(thread, body)) {
            still.since = 0;
            continue;
        }
        const Spot at = Where(thread, body);
        if (!still.since || Between(at, still.at) > kCampRoom) still.at = at, still.since = now;
    }
}

void ToolkitSummary() {
    const KitMatch& tk = g.tk;
    char bursts[256] = "none";
    size_t used = 0;
    for (int i = 0; i < kBurstKinds; ++i) {
        if (tk.bursts[i]) used += (size_t)snprintf(bursts + used, sizeof bursts - used, "%s%s %d", used ? ", " : "", kBursts[i].name, tk.bursts[i]);
    }
    Log("squad: toolkit in that match (aiming option %d): attachments %d asked, %d shown by the game; Bursts used: %s (%d played by the game too; the human in a bot's Bullet Time %d time(s), %d with the game's bullet time, the film %d time(s)); rolls by the game's command %d (%d of %d looked at moved the bot); "
        "grabs %d (%d hurt, %d did nothing)%s; crouched to fire %d time(s) (%d seen)%s; lines %d (%d heard playing)%s; smoke %d, duck taunts %d",
        tk.aim, tk.attachAsked, tk.attachTaken, bursts, tk.gameBursts, tk.slowMotions, tk.nativeSlows, tk.filmSlows, tk.rolls - tk.animRolls, tk.rollsMoved[0], tk.rollsJudged[0], tk.grapples,
        tk.grapplesHurt, tk.grapplesMissed, tk.grappleOff ? ", given up" : "", tk.crouches, tk.crouchesSeen, tk.crouchOff ? ", given up" : "", tk.voices,
        tk.voicesPlayed, tk.speechOff ? ", given up" : "", tk.smokes, tk.duckTaunts);
    int ready = 0;
    for (const bool there : tk.animReady) ready += there ? 1 : 0;
    Log("squad: ... animations (gunmen's roll, players' throw and shootdodge) %s: rolls by them %d (%d of %d looked at moved the bot)%s; throws with them %d",
        ready == kAnimDictCount ? "loaded" : ready ? "partly loaded" : "not loaded", tk.animRolls, tk.rollsMoved[1], tk.rollsJudged[1],
        tk.rollAnimOff ? ", given up" : "", tk.throwsAnim);
    for (int i = 0; i < kWeaponCount; ++i) {
        if (tk.notLoaded[i]) Log("squad: ... the game had not loaded %s %d time(s) when a bot was armed", kWeapons[i].name, tk.notLoaded[i]);
    }
}
