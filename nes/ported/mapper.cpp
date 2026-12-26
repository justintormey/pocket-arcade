/*
** Nofrendo (c) 1998-2000 Matthew Conte (matt@conte.com)
**
**
** This program is free software; you can redistribute it and/or
** modify it under the terms of version 2 of the GNU Library General
** Public License as published by the Free Software Foundation.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
** Library General Public License for more details.  To obtain a
** copy of the GNU Library General Public License, write to the Free
** Software Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
**
** Any permitted reproduction of these routines, in whole or in part,
** must bear this legend.
**
**
** mapper.cpp: memory map, cartridges 0 to 4, pad and sound registers. From
** nes/mem.c, input.c, apu.c and mappers/map00[0-4].c of retro-go's nofrendo;
** rewritten in 2026: every bank is worked out again from the registers after a
** write, and sound is only the counters that games can read.
**
*/
#include "core.h"
#include <stdlib.h>
#include <string.h>

// ---- Cartridge ----

static void setPrg(Nes &n, int slot, int bank) {     // 8 KB; a negative bank counts from the end
  int count = n.prgSize / 0x2000;
  if (bank < 0) bank += count;
  uintptr_t base = (uintptr_t)n.prg + (bank % count) * 0x2000 - (0x8000 + slot * 0x2000);
  for (int i = 0; i < 4; i++) n.rd[16 + slot * 4 + i] = base;
}

static void setChr(Nes &n, int slot, int bank, int count = 1) {   // 1 KB each
  const uint8_t *from = n.chrRam ? n.chrRam : n.chrRom;
  int pages = n.chrRam ? NES_CHR_PAGE / 0x400 : n.chrSize / 0x400;
  for (int i = 0; i < count; i++) n.chr[slot + i] = from + (bank + i) % pages * 0x400;
}

static void setMirror(Nes &n, Mirror m) {
  static const uint8_t PAGES[5][4] = {{0, 0, 1, 1}, {0, 1, 0, 1}, {0, 0, 0, 0}, {1, 1, 1, 1}, {0, 1, 2, 3}};
  n.mirror = n.fourScreen ? MIRROR_FOUR : m;
  for (int i = 0; i < 4; i++) n.nt[i] = n.vram + PAGES[n.mirror][i] * 0x400;
}

static void setPrg16(Nes &n, int slot, int bank) {
  setPrg(n, slot, bank * 2);
  setPrg(n, slot + 1, bank * 2 + 1);
}

static void mmc1(Nes &n) {           // reg: control, CHR 0, CHR 1, PRG
  static const Mirror MIRRORS[4] = {MIRROR_LOW, MIRROR_HIGH, MIRROR_V, MIRROR_H};
  int mode = n.reg[0] >> 2 & 3, bank = n.reg[3] & 15;
  int outer = n.prgSize > 0x40000 ? n.reg[1] & 16 : 0;   // 512 KB boards choose a half with a CHR line
  int last = n.prgSize > 0x40000 ? 15 : n.prgSize / NES_PRG_PAGE - 1;
  setMirror(n, MIRRORS[n.reg[0] & 3]);
  setPrg16(n, 0, outer | (mode < 2 ? bank & 14 : mode == 2 ? 0 : bank));
  setPrg16(n, 2, outer | (mode < 2 ? bank | 1 : mode == 2 ? bank : last));
  if (n.reg[0] & 16) {
    setChr(n, 0, n.reg[1] * 4, 4);
    setChr(n, 4, n.reg[2] * 4, 4);
  } else setChr(n, 0, (n.reg[1] & 30) * 4, 8);
}

static void mmc3(Nes &n) {           // reg: R0 to R7, then the select register
  int chr = n.reg[8] & 0x80 ? 4 : 0, prg = n.reg[8] & 0x40 ? 2 : 0;
  setChr(n, chr, n.reg[0] & 0xFE, 2);
  setChr(n, chr ^ 2, n.reg[1] & 0xFE, 2);
  for (int i = 0; i < 4; i++) setChr(n, (chr ^ 4) + i, n.reg[2 + i]);
  setPrg(n, prg, n.reg[6] & 63);
  setPrg(n, 1, n.reg[7] & 63);
  setPrg(n, prg ^ 2, -2);
  setPrg(n, 3, -1);
}

void mapStart(Nes &n) {
  for (int i = 0; i < 4; i++) {
    n.rd[i] = (uintptr_t)n.ram - i * 0x800;
    n.rd[12 + i] = (uintptr_t)n.wram - 0x6000;
  }
  setMirror(n, n.mirror);
  setPrg16(n, 0, 0);
  setPrg(n, 2, -2);
  setPrg(n, 3, -1);
  setChr(n, 0, 0, 8);
  if (n.mapper == 1) {
    n.reg[0] = 12;
    n.shift = 16;
    mmc1(n);
  } else if (n.mapper == 4) {
    static const uint8_t START[8] = {0, 2, 4, 5, 6, 7, 0, 1};
    memcpy(n.reg, START, 8);
    mmc3(n);
  }
}

void mapWrite(Nes &n, uint32_t a, uint8_t v) {
  switch (n.mapper) {
    case 1:
      if (v & 0x80) { n.shift = 16; n.reg[0] |= 12; mmc1(n); break; }
      {
        bool full = n.shift & 1;     // the marker bit has come all the way down
        n.shift = n.shift >> 1 | (v & 1) << 4;
        if (!full) break;
        n.reg[a >> 13 & 3] = n.shift;
        n.shift = 16;
        mmc1(n);
      }
      break;
    case 2: setPrg16(n, 0, v); break;
    case 3: setChr(n, 0, v * 8, 8); break;
    case 4:
      switch (a & 0xE001) {
        case 0x8000: n.reg[8] = v; mmc3(n); break;
        case 0x8001: n.reg[n.reg[8] & 7] = v; mmc3(n); break;
        case 0xA000: setMirror(n, v & 1 ? MIRROR_H : MIRROR_V); break;
        case 0xC000: n.irqLatch = v; break;
        case 0xC001: n.irqReload = true; break;
        case 0xE000: n.irqOn = false; n.irq &= ~IRQ_MAPPER; break;
        case 0xE001: n.irqOn = true; break;
      }
  }
}

void mapLine(Nes &n) {
  if (n.mapper != 4) return;
  if (!n.irqCount || n.irqReload) { n.irqCount = n.irqLatch; n.irqReload = false; }
  else n.irqCount--;
  if (!n.irqCount && n.irqOn) n.irq |= IRQ_MAPPER;
}

// ---- Sound counters ----

static const uint8_t LENGTHS[32] = {10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14,
                                    12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};
static const uint16_t DMC_RATE[16] = {428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54};

static void halfFrame(Nes &n) {
  for (int i = 0; i < 4; i++) if (n.length[i] && !n.halt[i]) n.length[i]--;
}

NES_HOT void apuRun(Nes &n, int cycles) {
  n.frameClock += cycles;
  if (n.step == 0 && n.frameClock >= 14913) { halfFrame(n); n.step = 1; }
  int end = n.frameCtrl & 0x80 ? 37281 : 29829;
  if (n.frameClock >= end) {
    halfFrame(n);
    if (!(n.frameCtrl & 0xC0)) n.irq |= IRQ_FRAME;
    n.frameClock -= end + 1;
    n.step = 0;
  }
  if (!n.dmcLeft) return;
  n.dmcClock -= cycles;
  while (n.dmcClock <= 0 && n.dmcLeft) {
    n.dmcClock += DMC_RATE[n.dmcCtrl & 15] * 8;
    if (--n.dmcLeft) continue;
    if (n.dmcCtrl & 0x40) n.dmcLeft = n.dmcLen * 16 + 1;
    else if (n.dmcCtrl & 0x80) n.irq |= IRQ_DMC;
  }
}

static void apuWrite(Nes &n, uint32_t a, uint8_t v) {
  int ch = a >> 2 & 3;
  if (a < 0x4010) {
    if ((a & 3) == 0) n.halt[ch] = v & (ch == 2 ? 0x80 : 0x20);
    if ((a & 3) == 3 && n.soundOn >> ch & 1) n.length[ch] = LENGTHS[v >> 3];
  } else if (a == 0x4010) {
    n.dmcCtrl = v;
    if (!(v & 0x80)) n.irq &= ~IRQ_DMC;
  } else if (a == 0x4013) n.dmcLen = v;
  else if (a == 0x4015) {
    n.soundOn = v;
    for (int i = 0; i < 4; i++) if (!(v >> i & 1)) n.length[i] = 0;
    n.irq &= ~IRQ_DMC;
    if (!(v & 16)) n.dmcLeft = 0;
    else if (!n.dmcLeft) { n.dmcLeft = n.dmcLen * 16 + 1; n.dmcClock = DMC_RATE[n.dmcCtrl & 15] * 8; }
  } else if (a == 0x4017) {
    n.frameCtrl = v;
    n.frameClock = n.step = 0;
    if (v & 0x40) n.irq &= ~IRQ_FRAME;
    if (v & 0x80) halfFrame(n);
  }
}

// ---- Registers ----

uint8_t nesRead(Nes &n, uint32_t a) {
  if (a < 0x4000) return ppuRead(n, a);
  if (a == 0x4015) {
    uint8_t v = (n.dmcLeft ? 0x10 : 0) | (n.irq & IRQ_FRAME ? 0x40 : 0) | (n.irq & IRQ_DMC ? 0x80 : 0);
    for (int i = 0; i < 4; i++) v |= n.length[i] ? 1 << i : 0;
    n.irq &= ~IRQ_FRAME;
    return v;
  }
  if (a == 0x4016) {
    if (n.strobe) return 0x40 | (n.pad & 1);
    uint8_t v = 0x40 | (n.padShift & 1);
    n.padShift = n.padShift >> 1 | 0x80;
    return v;
  }
  return a == 0x4017 ? 0x40 : a >> 8;   // nobody on the second pad; elsewhere the bus keeps its last byte
}

void nesWrite(Nes &n, uint32_t a, uint8_t v) {
  if (a >= 0x8000) mapWrite(n, a, v);
  else if (a >= 0x6000) {
    uint8_t &to = n.wram[a - 0x6000];
    if (to != v) n.wramDirty |= 1 << (a >> 12 & 1);
    to = v;
  } else if (a < 0x4000) ppuWrite(n, a, v);
  else if (a == 0x4014) {
    uintptr_t base = n.rd[v >> 3];
    for (int i = 0; i < 256; i++) n.oam[(uint8_t)(n.oamAddr + i)] = base ? *(const uint8_t *)(base + (v << 8 | i)) : 0;
    n.oamDirty = true;
    n.left -= 513;
  } else if (a == 0x4016) {
    n.strobe = v & 1;
    if (n.strobe) n.padShift = n.pad;
  } else if (a < 0x4018) apuWrite(n, a, v);
}

// ---- Open and close ----

Nes *nesOpen(const uint8_t *rom) {
  Nes *n = (Nes *)calloc(1, sizeof(Nes));
  if (!n) return nullptr;
  n->mapper = rom[6] >> 4;
  n->battery = rom[6] & 2;
  n->fourScreen = rom[6] & 8;
  n->mirror = rom[6] & 1 ? MIRROR_V : MIRROR_H;
  n->prgSize = rom[4] * NES_PRG_PAGE;
  n->chrSize = rom[5] * NES_CHR_PAGE;
  n->prg = rom + 16;
  n->chrRom = n->prg + n->prgSize;
  if (!n->chrSize && !(n->chrRam = (uint8_t *)calloc(1, NES_CHR_PAGE))) { free(n); return nullptr; }
  n->oamDirty = true;
  mapStart(*n);
  cpuReset(*n);
  return n;
}

void nesClose(Nes *n) {
  if (!n) return;
  free(n->chrRam);
  free(n);
}
