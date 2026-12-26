// NES core made for the ESP32-C6, written from public NES documentation. nesApi is the way in.
#pragma once
#include "../game.h"

extern const GameApi nesApi;
struct NesSpeed { int game, drawn; };                // frames in the last second
NesSpeed nesSpeed();
void nesStep(bool draw);                             // one game frame now, without the clock: for speed tests
