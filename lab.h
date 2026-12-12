// Max Payne 3 KEX: what the test lab asked of this run.
//
// The lab (the owner's "KEX lab" folder) writes a file "MP3Kex.quiet" next to the plugin before it starts the game.
// The words in it are options for that one run, for example "background" or "nobody". No file: a normal run.
#pragma once

namespace kex {

// Call once at start, with the plugin's module handle.
void LabInit(void* pluginModule);

// Reads the lab's file again (the options may change between two loads of the logic library).
void LabReload();

// True when the lab's file has this word in it.
bool LabOption(const char* word);
// (Logic library: the word as the plugin hands it out, without the split words; and the split words of the run, read
// once from the lab's file at load. labsplit.cpp.)
bool HostLabOption(const char* word);
void ReadSplitWords();

// Split matches (logic library only): both arms of a lab A/B test in one match. A lab word "<word>-a" counts as
// "<word>" for the bots of odd slots (bit 0 of the slot set) and "<word>-b" for the others; "-c" / "-d" split the
// same way by bit 1 of the slot and "-e" / "-f" by bit 2, so up to three tests share a match, each bot in a different
// mix of arms (7 bots: a = slots 1 3 5 7, c = 2 3 6 7, e = 4 5 6 7). LabOption answers for the bot whose work is
// under way (a LabBot scope); outside one a split word counts as not given, and the log says so once per word. A
// word read for another bot inside one bot's scope follows the bot under way: such a rule cannot be split this way.
// The plugin's own word check takes letters, digits and '-', so "longhold-a" is one word to it.
// tools/scorecard.py reads the same rule (LabSplitOn) to put each bot's numbers in its arm.
constexpr bool LabSplitOn(int letter, int slot) {  // letter 0..5 = 'a'..'f'
    return slot > 0 && letter >= 0 && letter < 6 && (((slot >> (letter / 2)) & 1) != 0) == (letter % 2 == 0);
}
int LabBotSwap(int slot);  // (LabBot's work: the bot under way from now, the one before back; logic library only)
class LabBot {
public:
    explicit LabBot(unsigned slot) : before_(LabBotSwap((int)slot)) {}
    ~LabBot() { LabBotSwap(before_); }
    LabBot(const LabBot&) = delete;
    LabBot& operator=(const LabBot&) = delete;

private:
    int before_;
};
// One log line with the arms a bot plays in a split match ("lab: split arms of Rook (slot 1): longhold=on"), which
// tools/scorecard.py reads. Nothing outside a split match.
void LabLogArms(const char* name, unsigned slot);
// The arm a bot plays of the run's first split word: 1 the word acts on it, 0 it does not, -1 no split word. The
// spectate camera takes the other arm next, so a comparing reviewer sees both (spectate.inc SpecPickNext).
int LabFirstSplitArm(unsigned slot);

// The full path of a file next to the plugin. `out` holds 260 characters.
void LabPath(const wchar_t* name, wchar_t* out);

// Logic library: true in a game the lab started, that is when the lab's file "MP3Kex.quiet" lay next to the plugin as
// the library was loaded (the lab writes it before it starts the game and takes it away once the game is gone). The
// lab's switch files next to the plugin (MP3Kex.tour, MP3Kex.trace, MP3Kex.noidle, ...) count only then, and only then
// does the plugin ever move the human's fighter: a switch file left behind must never act in the owner's own games
// (2026-12-04: the survey tour, left on after the lab, moved the owner's player every 3 s in two of their matches).
bool LabGame();

}  // namespace kex
