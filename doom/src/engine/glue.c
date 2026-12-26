// Joins the Doom engine to this board. Replaces the C3 port's i_main, i_system,
// i_audio, lprintf and input files.
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "doomdef.h"
#include "doomtype.h"
#include "doomstat.h"
#include "d_main.h"
#include "d_event.h"
#include "i_system.h"
#include "i_video.h"
#include "i_sound.h"
#include "i_main.h"
#include "z_zone.h"
#include "m_menu.h"
#include "lprintf.h"
#include "global_data.h"
#include "esp_timer.h"
#include "../board.h"

const unsigned char *doom_iwad;
unsigned int doom_iwad_len;

const char *I_GetVersionString(char *buf, size_t sz) { snprintf(buf, sz, "Doom C6"); return buf; }
void I_Quit() { board_quit(); }

void I_Error(const char *error, ...) {
  static char msg[200];
  va_list v; va_start(v, error); vsnprintf(msg, sizeof msg, error, v); va_end(v);
  board_fatal(msg);
}

int lprintf(OutputLevels pri, const char *s, ...) {
  static char msg[160];
  va_list v; va_start(v, s); vsnprintf(msg, sizeof msg, s, v); va_end(v);
  board_log(msg);
  return 0;
}

int I_GetTime(void) {
  static int64_t start;
  int64_t now = esp_timer_get_time();
  if (!start) start = now;
  return (int)((now - start) * TICRATE / 1000000);
}

// In menus FIRE also selects. A key's release always matches what its press was sent as.
void I_ProcessKeyEvents() {
  if (board_pause_wanted(_g->menuactive) && _g->gamestate == GS_LEVEL && !_g->demoplayback) M_StartControlPanel();
  static unsigned char sentAs[16];
  int key; bool down;
  while (board_next_key(&key, &down)) {
    if (down) sentAs[key] = (_g->menuactive && key == KEYD_B) ? KEYD_A : key;
    event_t ev = {0};
    ev.type = down ? ev_keydown : ev_keyup;
    ev.data1 = sentAs[key] ? sentAs[key] : key;
    D_PostEvent(&ev);
  }
  const player_t *p = &_g->player;
  if (_g->gamestate != GS_LEVEL) board_glow(0, 0, 0);
  else if (p->damagecount) board_glow(60, 0, 0);
  else if (p->extralight) board_glow(60, 35, 0);
  else if (p->bonuscount) board_glow(20, 20, 0);
  else board_glow(0, 0, 0);
}

// No speaker on this board.
void I_Init(void) {}
void I_InitSound(void) {}
void I_ShutdownSound(void) {}
int I_StartSound(int id, int channel, int vol, int sep) { return -1; }
void I_InitMusic(void) {}
void I_SetMusicVolume(int volume) {}
void I_PauseSong(int handle) {}
void I_ResumeSong(int handle) {}
void I_PlaySong(int handle, int looping) {}
void I_StopSong(int handle) {}

void doom_main(const unsigned char *wad, unsigned len) {
  doom_iwad = wad; doom_iwad_len = len;
  I_PreInitGraphics();
  Z_Init();
  InitGlobals();
  _g->alwaysRun = 1;
  D_DoomMain();
  Z_Close();
}
