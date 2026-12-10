// Max Payne 3 KEX: a moment on the game's own main thread a few times a second, also while no match runs.
//
// Between matches no mode script runs, so the script work (scripttick.h) stands still in every menu. The game's
// window is asked, the way Windows offers it to any program for its own windows, to hand its messages to the plugin
// first; a timer message then gives the plugin its moment on the thread that owns the window. Nothing of the game's
// code or data is changed, and the window has its own message function back when the logic library stops.
#pragma once
namespace kex {
using UiWorkFn = void (*)(unsigned long nowMs);
// Call when the logic library starts (any thread). `work` (may be null) is then called on the window's thread;
// `keepFocus`: the window's "you lost the front" messages never reach the game (lab word keepfocus).
void UiTickStart(UiWorkFn work, bool keepFocus);
// Call often (any thread): a start before the game had its window looks for it again every 2 s.
void UiTickRetry(unsigned long nowMs);
// Call when the logic library stops (any thread but the window's).
void UiTickStop();
}  // namespace kex
