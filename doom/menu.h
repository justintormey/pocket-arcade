// The menu on the board's own screen. It is a game like the others, so the same loop runs it.
#pragma once
#include "src/game.h"

enum { G_MENU, G_DOOM, G_BRICKS, G_SLEIGH, G_GB, G_COUNT };
extern const GameApi menuApi;
void menuProgress(const char *what, int percent, Frame *out);    // the picture while a game is loading

// from doom.ino
extern const char *AP_NAME;
const char *menuRom();       // title of the loaded game, "" if none
const char *menuErr();       // something to tell the player, "" if nothing
void menuErrSeen();
bool phoneReady();
void gameWant(int game);
