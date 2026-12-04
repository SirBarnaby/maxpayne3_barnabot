// Max Payne 3 KEX: the survey tour (lab aid for the bot rework, milestone M1: nav data for every map).
//
// With the file MP3Kex.tour next to the plugin, every match surveys its level (survey.h) when the tour lists it and
// its survey is not done yet, and the host lobby sets the next match to the next level still to do. A level too big
// for one match goes on from the row it got to. Only in a game the lab started (lab.h LabGame): a tour file left next
// to the plugin does nothing in the owner's own games.
//
// MP3Kex.tour, one level a line ('#' starts a note): "level location x0 y0 x1 y1 step top bottom [ms a turn]";
// location is the map's place in the MATCH SETTINGS list of maps. A line "duration <choice>" sets the matches'
// DURATION choice (4: 5 minutes). What is done is kept in traces\tour.txt, one line a level: "level rows matches done".
// Lab file MP3Kex.goto (a map's place in the list): the next match goes there once, between two of the tour's.
#pragma once
#include <cstdint>

namespace kex {

// Every peek turn (script thread, in a match and between): starts the level's survey when the tour wants it, and
// writes down what a survey of the tour got done.
void TourStep(void* scriptThread, unsigned long now);
// From the menu work while the host lobby is up: the next match goes to the next level still to do.
void TourLobby(uint32_t manager, uint32_t list);

}  // namespace kex
