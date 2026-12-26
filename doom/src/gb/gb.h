// How fast the game runs, for the board to print. Real speed is 60 game frames a second (59.7).
#pragma once
struct GbSpeed { int game, drawn; };                 // a second: frames run, frames drawn. 0 while paused
GbSpeed gbSpeed();
