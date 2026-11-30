// Max Payne 3 KEX, stage 2: a LAN match that starts with one human.
//
// Every mode's record says how many players the mode needs. The lobby will not start a match with fewer, and the mode
// script goes back to the lobby when fewer are present. While the session is an offline LAN one (see session.h), the
// number in the record of the mode chosen in the lobby is held at 1. When the session stops being one, every changed
// record gets its own number back. This is a change to one number in the game's data; no code is touched.
#pragma once

namespace kex {

// Call a few times a second. Returns +1 when the session just became an offline LAN one (solo start available),
// -1 when it just stopped being one, 0 otherwise.
int SoloTick();

}  // namespace kex
