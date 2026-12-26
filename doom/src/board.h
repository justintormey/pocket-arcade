// What the engine needs from the board (implemented in doom.ino).
#pragma once
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
void board_log(const char *msg);
void board_fatal(const char *msg);                 // shows the message, then restarts
void board_quit(void);                             // back to the game menu
bool board_stop_wanted(void);                      // true: leave Doom now
bool board_pause_wanted(bool menuUp);              // tells the board if Doom's menu is up; true once: open it
void lcd_set_pal(const uint8_t *rgb);              // 256 r,g,b entries
void lcd_render_fb(const uint8_t *fb);             // 240x160, one byte per pixel
bool board_next_key(int *key, bool *down);         // next queued KEYD_x change
void board_glow(uint8_t r, uint8_t g, uint8_t b);
void board_load(uint8_t *to, unsigned size, unsigned offset);
void board_save(const uint8_t *from, unsigned size, unsigned offset);
void doom_main(const unsigned char *wad, unsigned len);   // engine side; returns when board_stop_wanted, only good for one run
#ifdef __cplusplus
}
#endif
