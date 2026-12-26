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
** ppu.cpp: picture unit and the frame loop. From nes/ppu.c and nes/nes.c of
** retro-go's nofrendo; rewritten in 2026 around one line buffer that is squeezed
** to the panel's 172 rows, with sprite lists, and with status bits that stay
** right on frames that are not drawn.
**
*/
#include "core.h"
#include <string.h>

enum { SHOW_BG = 0x08, SHOW_SPRITES = 0x10, RENDERING = SHOW_BG | SHOW_SPRITES };
enum { ST_OVERFLOW = 0x20, ST_HIT = 0x40, ST_VBLANK = 0x80 };
// Pixels in the line buffer: background is palette * 4 + 0..3, sprites add 16.
// HIDDEN marks a background pixel that already covers a sprite, so no later sprite may show there.
enum : uint8_t { SPRITE_PIXEL = 0x10, HIDDEN = 0x20 };
enum { FIRST_LINE = 6 };             // of the 240 lines, 229 are shown

// Four pattern bits to four pixel bytes, leftmost first in memory
#define S4(n) ((n) >> 3 & 1u) | ((n) >> 2 & 1u) << 8 | ((n) >> 1 & 1u) << 16 | ((n) & 1u) << 24
static const uint32_t SPREAD[16] NES_HOT_DATA = {
  S4(0), S4(1), S4(2), S4(3), S4(4), S4(5), S4(6), S4(7), S4(8), S4(9), S4(10), S4(11), S4(12), S4(13), S4(14), S4(15)};

static void setColors(Nes &n) {
  uint8_t keep = n.mask & 1 ? 0x30 : 0x3F;
  for (int i = 0; i < 32; i++) n.color[i] = n.color[i | HIDDEN] = n.palRam[i & 3 ? i : 0] & keep;
}

uint8_t ppuRead(Nes &n, uint32_t a) {
  switch (a & 7) {
    case 2: {
      // An instruction reads in its last cycle, which is about 3 cycles (9 dots) after it began
      if (n.hitWait && n.endDot - n.left * 3 + 9 >= n.hitDot) { n.status |= ST_HIT; n.hitWait = false; }
      uint8_t st = n.status;
      n.status &= ~ST_VBLANK;
      n.second = false;
      return n.bus = (st & 0xE0) | (n.bus & 0x1F);
    }
    case 4: return n.bus = n.oam[n.oamAddr];
    case 7: {
      uint32_t at = n.v & 0x3FFF;
      n.v += n.ctrl & 4 ? 32 : 1;
      uint8_t old = n.readBuf;
      n.readBuf = at < 0x2000 ? n.chr[at >> 10][at & 0x3FF] : n.nt[at >> 10 & 3][at & 0x3FF];
      return n.bus = at < 0x3F00 ? old : n.palRam[at & 0x1F];
    }
  }
  return n.bus;
}

void ppuWrite(Nes &n, uint32_t a, uint8_t v) {
  n.bus = v;
  switch (a & 7) {
    case 0:
      if (~n.ctrl & v & 0x80 && n.status & ST_VBLANK) {   // NMI switched on during vblank: it comes at once
        n.nmi = true;
        n.hold = n.left;
        n.left = 0;
      }
      if ((n.ctrl ^ v) & 0x20) n.oamDirty = true;
      n.ctrl = v;
      n.t = (n.t & ~0x0C00) | (v & 3) << 10;
      break;
    case 1: n.mask = v; setColors(n); break;
    case 3: n.oamAddr = v; break;
    case 4: n.oam[n.oamAddr++] = v; n.oamDirty = true; break;
    case 5:
      if (!n.second) { n.t = (n.t & ~0x001F) | v >> 3; n.fineX = v & 7; }
      else n.t = (n.t & ~0x73E0) | (v & 7) << 12 | (v & 0xF8) << 2;
      n.second = !n.second;
      break;
    case 6:
      if (!n.second) n.t = (n.t & 0x00FF) | (v & 0x3F) << 8;
      else n.v = n.t = (n.t & 0xFF00) | v;
      n.second = !n.second;
      break;
    case 7: {
      uint32_t at = n.v & 0x3FFF;
      n.v += n.ctrl & 4 ? 32 : 1;
      if (at >= 0x3F00) {
        n.palRam[at & 0x1F] = v & 0x3F;
        if (!(at & 3)) n.palRam[(at & 0x1F) ^ 0x10] = v & 0x3F;   // 3F10 is 3F00, and so on
        setColors(n);
      } else if (at >= 0x2000) n.nt[at >> 10 & 3][at & 0x3FF] = v;
      else if (n.chrRam) const_cast<uint8_t *>(n.chr[at >> 10])[at & 0x3FF] = v;
    }
  }
}

NES_HOT static void drawBackground(Nes &n) {
  uint32_t v = n.v, fineY = v >> 12 & 7, coarseY = v >> 5 & 31, x = v & 31;
  const uint8_t *const *chr = n.chr + (n.ctrl & 0x10 ? 4 : 0);
  const uint8_t *nt = n.nt[v >> 10 & 3];
  uint32_t *out = n.lineBuf, *end = out + 66;
  while (out < end) {
    uint32_t tile = nt[coarseY << 5 | x];
    uint32_t attr = nt[0x3C0 | (coarseY >> 2) << 3 | x >> 2] >> ((coarseY & 2) << 1 | (x & 2)) & 3;
    const uint8_t *row = chr[tile >> 6] + ((tile & 63) << 4 | fineY);
    uint32_t lo = row[0], hi = row[8], pal = attr * 0x04040404u;
    out[0] = SPREAD[lo >> 4] | SPREAD[hi >> 4] << 1 | pal;
    out[1] = SPREAD[lo & 15] | SPREAD[hi & 15] << 1 | pal;
    out += 2;
    if (++x == 32) { x = 0; nt = n.nt[(v >> 10 & 3) ^ 1]; }
  }
}

// Which sprites are on which line: the first eight, and how many in all
static void listSprites(Nes &n) {
  memset(n.spriteCount, 0, sizeof n.spriteCount);
  int tall = n.ctrl & 0x20 ? 16 : 8;
  for (int i = 0; i < 64; i++)
    for (int y = n.oam[i * 4] + 1, end = y + tall; y < end && y < 240; y++) {
      if (n.spriteCount[y] < 8) n.sprites[y][n.spriteCount[y]] = i;
      n.spriteCount[y]++;
    }
  n.oamDirty = false;
}

NES_HOT static void drawSprites(Nes &n, int y, int count) {
  uint8_t *line = (uint8_t *)n.lineBuf + n.fineX;
  int left = n.mask & 4 ? 0 : 8;
  for (int k = 0; k < count; k++) {
    int id = n.sprites[y][k];
    const uint8_t *o = n.oam + id * 4;
    uint32_t row = y - 1 - o[0], tile = o[1], attr = o[2], page;
    if (n.ctrl & 0x20) {
      if (attr & 0x80) row ^= 15;
      page = tile & 1 ? 4 : 0;
      tile = (tile & 0xFE) | row >> 3;
      row &= 7;
    } else {
      if (attr & 0x80) row ^= 7;
      page = n.ctrl & 8 ? 4 : 0;
    }
    const uint8_t *p = n.chr[page | tile >> 6] + ((tile & 63) << 4 | row);
    uint32_t lo = p[0], hi = p[8];
    if (!(lo | hi)) continue;
    uint8_t base = SPRITE_PIXEL | (attr & 3) << 2;
    for (int i = 0, x = o[3]; i < 8 && x < 256; i++, x++) {
      int bit = attr & 0x40 ? i : 7 - i;
      uint32_t c = (lo >> bit & 1) | (hi >> bit & 1) << 1;
      if (!c || x < left) continue;
      uint8_t under = line[x];
      if (id == 0 && under & 3 && x < 255 && !(n.status & ST_HIT) && !n.hitWait && n.mask & SHOW_BG) {
        n.hitWait = true;
        n.hitDot = x + 2;
      }
      if (under & (SPRITE_PIXEL | HIDDEN)) continue;   // an earlier sprite has this place
      line[x] = attr & 0x20 && under & 3 ? under | HIDDEN : base | c;
    }
  }
}

// The picture gets smaller by letting two neighbours share a place, chosen so that text in 8 x 8 letters stays whole:
// the last column of a letter with the first of the next, and the same for rows, since one of the two is nearly
// always the gap. Rows need one more pair, the fourth and fifth of a letter.

// 256 pixels to 224
NES_HOT static void squeezeRow(const uint8_t *in, const uint8_t *color, uint8_t *out) {
  uint8_t c6 = color[in[0]], c7 = c6, empty = color[0];
  for (int i = 0; i < 32; i++, in += 8, out += 7) {
    out[0] = c7 != empty && c7 != c6 ? c7 : color[in[0]];
    out[1] = color[in[1]];
    out[2] = color[in[2]];
    out[3] = color[in[3]];
    out[4] = color[in[4]];
    out[5] = color[in[5]];
    out[6] = c6 = color[in[6]];
    c7 = color[in[7]];
  }
}

static inline uint32_t sameBytes(uint32_t a, uint32_t b) {   // 0xFF in each byte where a and b (under 128) agree
  return (~((a ^ b) + 0x7F7F7F7F) >> 7 & 0x01010101) * 0xFF;
}

// Lines to rows, 4 to 3
NES_HOT static void showLine(Nes &n, int y) {
  int k = y - FIRST_LINE, part = k & 3, row = (k >> 2) * 3 + (part + 1) / 2;
  if (k < 0 || row >= NES_H) return;
  const uint8_t *in = (uint8_t *)n.lineBuf + n.fineX;
  uint8_t *out = n.px + row * NES_W;
  if (part != 2) return squeezeRow(in, n.color, out);
  uint32_t next[NES_W / 4];          // shares the row that the line before it has filled
  squeezeRow(in, n.color, (uint8_t *)next);
  uint32_t *to = (uint32_t *)out;
  const uint32_t *above = to - NES_W / 4;
  uint32_t empty = n.color[0] * 0x01010101u;
  bool gap = !(y & 7);
  for (int i = 0; i < NES_W / 4; i++) {
    uint32_t m = sameBytes(to[i], above[i]);
    if (gap) m |= sameBytes(to[i], empty);
    to[i] = (to[i] & ~m) | (next[i] & m);
  }
}

NES_HOT static void drawLine(Nes &n, int y) {
  int count = 0;
  if (n.mask & RENDERING) {
    if (n.oamDirty) listSprites(n);
    count = n.spriteCount[y];
    if (count > 8) { n.status |= ST_OVERFLOW; count = 8; }
  }
  bool zero = count && n.sprites[y][0] == 0 && !(n.status & ST_HIT);
  if (!n.px && !zero) return;        // nothing on this line can be noticed
  if (n.mask & SHOW_BG) {
    drawBackground(n);
    if (!(n.mask & 2)) memset((uint8_t *)n.lineBuf + n.fineX, 0, 8);
  } else memset(n.lineBuf, 0, sizeof n.lineBuf);
  if (n.mask & SHOW_SPRITES) drawSprites(n, y, n.px ? count : 1);
  if (n.px) showLine(n, y);
}

static void runTo(Nes &n, int from, int dot) {
  int total = n.dots + dot - from;
  n.endDot = dot;
  n.dots = total % 3;
  cpuRun(n, total / 3);
}

NES_HOT static void nextRow(Nes &n) {        // the address moves down a line and back to the left edge
  if ((n.v & 0x7000) != 0x7000) n.v += 0x1000;
  else {
    uint32_t y = n.v >> 5 & 31;
    n.v &= ~0x73E0;
    if (y == 29) n.v ^= 0x0800;
    else n.v |= (y + 1 & 31) << 5;
  }
  n.v = (n.v & ~0x041F) | (n.t & 0x041F);
}

// One frame, from the start of vblank to the end of the picture
NES_HOT void nesFrame(Nes &n, uint8_t pad, uint8_t *px) {
  n.pad = pad;
  n.px = px;
  for (int line = 241; line < 262 + 241; line++) {
    int y = line % 262, end = 341;
    if (y == 241) {
      bool on = n.ctrl & 0x80;
      n.status |= ST_VBLANK;
      runTo(n, 0, 18);               // a loop that polls the bit gets a moment to see it
      if (on && n.ctrl & 0x80 && n.status & ST_VBLANK) n.nmi = true;
      runTo(n, 18, end);
    } else if (y == 261) {
      n.status = 0;
      runTo(n, 0, 256);
      if (n.mask & RENDERING) { nextRow(n); mapLine(n); }
      runTo(n, 256, 304);
      if (n.mask & RENDERING) {
        n.v = n.t;
        if (n.oddFrame) end = 340;
      }
      runTo(n, 304, end);
      n.oddFrame = !n.oddFrame;
    } else if (y < 240) {
      drawLine(n, y);
      runTo(n, 0, 256);
      if (n.mask & RENDERING) { nextRow(n); mapLine(n); }
      runTo(n, 256, end);
      if (n.hitWait) { n.status |= ST_HIT; n.hitWait = false; }
    } else runTo(n, 0, end);
    apuRun(n, 114);
  }
}
