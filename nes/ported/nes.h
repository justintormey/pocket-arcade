// Plays NES games (nofrendo's core, cut down). The game file is read in place from host_rom().
#pragma once
#include "../game.h"

struct NesSpeed { int game, drawn; };   // frames in the last second: played, and shown
NesSpeed nesSpeed();
extern const GameApi nesApi;
