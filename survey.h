// Max Payne 3 KEX: the level survey (lab aid for the bot rework, milestone M0).
//
// The game's own ground probe (gangwars.h GroundUnder) is asked over a grid of the level, column by column: from
// `ztop` down, every surface found, then again from just under it, until nothing more is found or `zbottom` is passed.
// The surfaces of each column go into plugins\traces\survey-<local date and time>-L<level>.txt; the nav mesh for the
// rework is built from that file outside the game. The work is spread over frames, at most kSurveyMsPerFrame each,
// so the game keeps running. Script thread only.
//
// File (text, "mp3kex-survey 2"): '#' lines describe the survey; every column with ground is one line "x y z1 z2 ...",
// the surfaces' heights from the top down, then one line "E x y" with three numbers for each of those surfaces: the
// room over it (m, up to 3), and the walls toward the column before it in the row (x - step) and toward the one before
// it in the line of rows (y - step), measured with the game's line probe (worldprobe.h): bits 1, 2, 4 when the level
// line 0.4, 0.9 or 1.5 m over the floor meets something, -1 when that column has no surface within 0.6 m up or down.
// Columns with nothing are left out.
#pragma once

namespace kex {

struct SurveyBox {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // the corners on the flat
    float step = 0.5f;                     // metres between columns
    float ztop = 0, zbottom = 0;           // from where down, and how far
    float msPerTurn = 0;                   // the time a turn may take (ms); 0: the usual
};

// Starts a survey of `box` on the present level (`level`, for the file's name), from its row `firstRow` on (a
// survey cut short by the end of its match goes on in the next). A running survey is stopped first. False when the
// box makes no sense or the file cannot be made (the reason is logged).
bool SurveyStart(const SurveyBox& box, int level, unsigned long now, long firstRow = 0);
// Stops a running survey; its file keeps what was surveyed so far.
void SurveyStop(const char* why, unsigned long now);
// Whether a survey runs; of the present or last survey: its level, the rows of its box done (all before the next
// column), and whether it got through all of them.
bool SurveyRunning();
int SurveyLevel();
long SurveyRowsDone();
bool SurveyComplete();
// Call every script tick: does the next columns, within the time allowed for one frame.
void SurveyStep(void* scriptThread, unsigned long now);
// How long one probe took, on average, over `count` probes around a place, and how many found ground (lab "probes").
void SurveyTimeProbes(float x, float y, float z, float radius, int count);

}  // namespace kex
