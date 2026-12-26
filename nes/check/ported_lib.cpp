// ported, with the same tap
#include <string.h>
#include <stdint.h>
static uint8_t whole[240][256];
#define TAP(n, line) do { for (int i = 0; i < 256; i++) whole[line][i] = (n).color[((uint8_t *)(n).lineBuf)[(n).fineX + i]]; } while (0)
#include "cpu.cpp"
#include "ppu.cpp"
#include "mapper.cpp"
#include "header.h"
#include <stdio.h>
static Nes *nes; static uint8_t small[NES_W * NES_H];
extern "C" {
int lib_open(const uint8_t *r, uint32_t len, char *err, int n) { char t[17]; memset(whole, 0, sizeof whole); return nesHeaderOk(r, len, t, err, n) && (nes = nesOpen(r)); }
void lib_step(uint8_t pad, int draw) { nesFrame(*nes, pad, draw ? small : nullptr); }
void lib_close() { nesClose(nes); nes = nullptr; }
int lib_jammed() { return nes->jammed; }
const uint8_t *lib_full() { return whole[0]; }
const uint8_t *lib_ram() { return nes->ram; }
}
