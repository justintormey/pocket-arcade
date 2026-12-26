// What a game gives the board, and what the board gives a game. See openspec design.md.
#pragma once
#include <stdint.h>
#include <stdbool.h>

enum : uint16_t { PAD_A = 1, PAD_B = 2, PAD_SELECT = 4, PAD_START = 8, PAD_RIGHT = 16, PAD_LEFT = 32, PAD_UP = 64, PAD_DOWN = 128 };
struct Pad { uint16_t held, pressed; bool tiltOn; int8_t tilt; };    // pressed: went down since last frame, even if already up; tilt -100..100
struct Frame { uint8_t *px; int w, h, outW; const uint16_t *pal; };  // 8-bit pixels, 256 RGB565 entries, outW = width on the 320x172 screen
struct GameState { const char *state; int score, best, level, lines; };
struct GameApi {
  const char *id;
  bool (*start)(uint32_t seed, char *err, int errLen);               // false: err says why in plain words
  bool (*frame)(const Pad &pad, uint32_t ms, Frame *out);            // true: out needs drawing
  void (*pause)();
  void (*state)(GameState *);
  void (*stop)();
};
extern const GameApi bricksApi, sleighApi, gbApi, nesApi;

extern "C" {
int host_kv_get(const char *key, int dflt);
void host_kv_set(const char *key, int v);
const uint8_t *host_rom(uint32_t *len);                              // the loaded ROM, memory-mapped; null if none
int host_save_read(uint8_t *to, uint32_t n);                         // bytes read; 0 if this ROM has no save yet
void host_save_write(const uint8_t *from, uint32_t n, uint32_t at);  // slow (flash)
bool host_save_ok();                                                 // did the last host_save_write work?
}
