// own, with a tap that copies every full 256-pixel line as NES colours before it is squeezed
#include <string.h>
#include <stdint.h>
static uint8_t whole[240][256];
#define TAP(n, line, px) do { for (int i = 0; i < 256; i++) { int c = (px)[i] & 31; whole[line][i] = (n)->pals[c & 3 ? c : 0] & ((n)->mask & 1 ? 0x30 : 0x3F); } } while (0)
#include "nes.cpp"
static const uint8_t *rom; static uint32_t romLen;
const uint8_t *host_rom(uint32_t *len) { *len = romLen; return rom; }
extern "C" {
int lib_open(const uint8_t *r, uint32_t len, char *err, int n) { rom = r; romLen = len; memset(whole, 0, sizeof whole); return nesApi.start(1, err, n); }
void lib_step(uint8_t pad, int draw) { g->nes.pad = pad; nesStep(draw); }
void lib_close() { nesApi.stop(); }
int lib_jammed() { return g->nes.jam; }
const uint8_t *lib_full() { return whole[0]; }
const uint8_t *lib_ram() { return g->nes.ram; }
}
