// Max Payne 3 KEX: calling the game's script commands from the plugin.
//
// A command is called the way the game's own scripts call it: through the handler in the game's command table, with
// the arguments in 4-byte slots. Calls are only valid on the game's script thread (see scripttick.h), and the
// `thread` passed here is the script thread object the game handed to the command we are running inside.
// Commands that take the address of a script variable are not supported here: the game encodes those addresses
// relative to the script's own memory.
#pragma once
#include <cstdint>
#include <cstring>

namespace kex {

struct CommandResult {
    bool ok = false;  // false: the command is not in the game's table, nothing was called
    uint32_t slot[4] = {};
    int Int() const { return (int)slot[0]; }
    bool Bool() const { return slot[0] != 0; }
    float Float(int i = 0) const {
        float v;
        memcpy(&v, &slot[i], sizeof v);
        return v;
    }
};

// Calls the command with `count` argument slots. A command that is not registered is logged once and skipped.
CommandResult CallCommand(void* thread, uint32_t hash, const uint32_t* slots, int count);

inline uint32_t CommandSlot(float v) {
    uint32_t bits;
    memcpy(&bits, &v, sizeof bits);
    return bits;
}
inline uint32_t CommandSlot(int v) { return (uint32_t)v; }
inline uint32_t CommandSlot(uint32_t v) { return v; }
inline uint32_t CommandSlot(bool v) { return v ? 1u : 0u; }

// A text for a command that takes one (a name of an animation, for example). The game's commands read a text
// argument as a script address: a kind in the top three bits and a place below. Kind 0 counts from a fixed place in
// the game's data, so a copy of the text kept within reach of that place can be handed over. 0 when that is not
// possible (unknown game code, no free memory within reach); the command must then not be called. The copy lives
// until 64 more texts have been made.
uint32_t ScriptText(const char* text);

// A number for a command that takes one by reference (DELETE_OBJECT(&object), for example), kept within the same
// reach as the texts. `cell`, when given, is where the copy is, to read what the command wrote back. 0 when not
// possible; the copy lives until 64 more texts or numbers have been made.
uint32_t ScriptCell(uint32_t value, uint32_t** cell = nullptr);

// TASK_PLAY_ANIM (body, dictionary, animation, blend in, blend out, ms or -1, flags): ScriptText finds its texts' base
// through this command's handler.
const uint32_t kTaskPlayAnim = 0x5AB552C6;

template <typename... Args>
CommandResult Call(void* thread, uint32_t hash, Args... args) {
    const uint32_t slots[] = {CommandSlot(args)..., 0u};
    return CallCommand(thread, hash, slots, (int)sizeof...(args));
}

}  // namespace kex
