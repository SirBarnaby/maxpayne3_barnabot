// Max Payne 3 KEX: the game's avatars (the looks of its multiplayer menus) on bots (logic library).
//
// Lab stage: driven by the lab's peek commands, to find out whether a bot's body can wear an avatar. An avatar is
// a body (model) plus an outfit; the game loads both through its avatar system, not as a plain model.
// Script thread only.
#pragma once
#include <cstdint>

namespace kex {

// Lab: one log line per avatar slot the game knows (its number, body per sex, what is loaded).
void LooksLog();

// Lab: asks the game to load the avatar of the slot with this hash (sex 0 or 1, -1 = the one chosen in the menus)
// and remembers it for the bot in player slot `botSlot`. False when the game has no such avatar.
bool LookAsk(void* thread, uint32_t botSlot, uint32_t slotHash, int sex);

// For a match in which everybody chooses their own look: the look of the bot with this number (always the same one
// for a number, never the one the human chose) is asked for, for the bot that is or will be in player slot
// `botSlot`. Gives the model of its body, 0 when the game has no look to give.
// Whose look a bot takes: its own (Deathmatch: gang fighters and characters in turn), or the human's side (Payne
// Killer's others: the gang of the human's body, humanModel, on this map).
enum class LookSide { Own, HumansSide };
uint32_t LookForBot(void* thread, uint32_t botSlot, int number, LookSide side = LookSide::Own, uint32_t humanModel = 0);

// A hero's look for the bot in player slot `botSlot` (Payne Killer's Max and Passos, Run and Stun's first stunner):
// the avatar of the slot with this hash is asked for (once) and stands as the bot's look from now on, so the next
// body of its model gets the outfit (LooksOnNewBody). Gives the model, 0 when the game has no such avatar; `ready`:
// the game has it loaded, a body of it can be made now. LookForBot gives the bot its own look back.
uint32_t LookHero(void* thread, uint32_t botSlot, uint32_t slotHash, bool* ready);

// Lab: from its next life on, the bot's body is the one of the look asked for.
void LookGo(uint32_t botSlot);

// A bot has a new body: when it is the body of the look asked for, the outfit goes on.
void LooksOnNewBody(void* thread, uint32_t botSlot, uint32_t handle);

// Once per work round: logs how the loading of looks that were asked for gets on.
void LooksWork(void* thread, unsigned long nowMs);

// The match is over: nothing is remembered.
void LooksForget();

}  // namespace kex
