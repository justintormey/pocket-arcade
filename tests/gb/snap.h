// All that a game can see, from either copy of the emulator, to compare them.
#pragma once
#include <stdint.h>
#include <string.h>
struct Snap { uint16_t pc, sp, af, bc, de, hl; uint8_t ime, halt, wram[8192], vram[8192], oam[160], io[256], fb[160 * 144]; };
#define TAKE_SNAP(s, gb) do { \
  (s)->pc = (gb).cpu_reg.pc.reg; (s)->sp = (gb).cpu_reg.sp.reg; (s)->bc = (gb).cpu_reg.bc.reg; (s)->de = (gb).cpu_reg.de.reg; (s)->hl = (gb).cpu_reg.hl.reg; \
  (s)->af = (gb).cpu_reg.a << 8 | (gb).cpu_reg.f.reg; (s)->ime = (gb).gb_ime; (s)->halt = (gb).gb_halt; \
  memcpy((s)->wram, (gb).wram, 8192); memcpy((s)->vram, (gb).vram, 8192); memcpy((s)->oam, (gb).oam, 160); memcpy((s)->io, (gb).hram_io, 256); } while (0)
#ifdef __cplusplus
extern "C" {
#endif
void refStart(const uint8_t *rom);
int refFrame(uint8_t joypad, struct Snap *to);       // 0: it hit an instruction that does not exist
double refTime(int frames);                          // seconds
#ifdef __cplusplus
}
#endif
