// The picture, a line at a time, reduced on the way out from 256x240 to 224x172: 8 columns become 7 and 4 lines become 3,
// at the same place in every 8x8 tile. Two become one by keeping the one that differs from the pixel before, so a stroke
// one pixel thin is not lost, whatever its color. Which two was chosen by looking at text: letters are mostly 7 wide, and
// this way S, M and N stay themselves. Of the 240 lines, 4 to 232 are used.
// A picture pixel: bits 0-4 a color as in palette memory, 5 "a sprite hidden behind it" (only while drawing), 6-7 which copy of the palette.
#pragma once
#include "machine.h"

const int FIRST_LINE = 4, LAST_LINE = 232;
enum : uint8_t { SHOW_BG = 8, SHOW_SPRITES = 16, SHOWN = 24 };       // bits of mask

struct Bits { uint32_t lo, hi; };                    // 8 pixels, the leftmost in bit 7

static NES_INLINE Bits bgBits(const Nes *n, uint32_t column) {       // column of the line at v, 0-63
  uint32_t v = n->v;
  uint32_t tile = n->nt[(v >> 10 ^ column >> 5) & 3][(v & 0x3E0) | (column & 31)];
  const uint8_t *p = n->chr[(n->ctrl & 16) >> 2 | tile >> 6] + (tile & 63) * 16 + (v >> 12);
  return {p[0], p[8]};
}

static NES_INLINE Bits spriteBits(const Nes *n, const uint8_t *s, int row) {
  uint32_t tile = s[1], half = (n->ctrl & 8) >> 1, tall = n->ctrl & 32;
  if (s[2] & 0x80) row = (tall ? 15 : 7) - row;
  if (tall) { half = (tile & 1) << 2; tile = (tile & 0xFE) | row >> 3; row &= 7; }
  const uint8_t *p = n->chr[half | tile >> 6] + (tile & 63) * 16 + row;
  uint32_t b = p[0] | p[8] << 8;
  if (s[2] & 0x40) {                                 // mirrored
    b = (b & 0x0F0F) << 4 | (b >> 4 & 0x0F0F);
    b = (b & 0x3333) << 2 | (b >> 2 & 0x3333);
    b = (b & 0x5555) << 1 | (b >> 1 & 0x5555);
  }
  return {b & 255, b >> 8};
}

// Which sprites are on which line. Done when sprite memory has changed, not on every line.
static NES_HOT void findSprites(Nes *n) {
  n->spritesDirty = false;
  n->overLine = 255;
  memset(n->sprCount, 0, sizeof n->sprCount);
  int tall = n->ctrl & 32 ? 16 : 8;
  for (int i = 0; i < 64; i++) {
    int from = n->oam[i * 4] + 1, to = from + tall;
    for (int y = from; y < to && y < 240; y++) {
      if (n->sprCount[y] < 8) n->sprList[y][n->sprCount[y]++] = i * 4;
      else if (y < n->overLine) n->overLine = y;
    }
  }
}

// Where on this line sprite 0 first touches the background: a dot number, or -1. The same whether or not the line is drawn.
static NES_HOT int spriteZeroHit(const Nes *n, int line) {
  int row = line - n->oam[0] - 1;
  if (row < 0 || row >= (n->ctrl & 32 ? 16 : 8) || (n->mask & SHOWN) != SHOWN || n->status & 0x40) return -1;
  uint32_t x = n->oam[3];
  Bits s = spriteBits(n, n->oam, row);
  uint32_t hit = s.lo | s.hi;
  if (!hit) return -1;
  uint32_t at = x + n->fineX, column = (n->v & 31) + (at >> 3);
  Bits l = bgBits(n, column), r = bgBits(n, column + 1);
  hit &= ((l.lo | l.hi) << 8 | r.lo | r.hi) >> (8 - (at & 7));
  if (x < 8 && (n->mask & 6) != 6) hit &= 255 >> (8 - x);            // the left 8 columns are switched off
  if (x > 247) hit &= 255 << (x - 247);              // never in column 255
  hit &= 255;
  for (int i = 0; i < 8; i++) if (hit << i & 0x80) return x + i + 2;
  return -1;
}

static NES_HOT void drawTiles(const Nes *n, uint32_t *out) {         // 33 tiles; the first starts fineX before the picture
  const uint32_t v = n->v, copy = n->palBank * 0x01010101u, row = (v & 0x380) >> 4, low = v >> 4 & 4, fineY = v >> 12;
  const uint8_t *const *chr = n->chr + ((n->ctrl & 16) >> 2);
  uint32_t column = v & 31, which = v >> 10 & 3;
  const uint8_t *nt = n->nt[which], *names = nt + (v & 0x3E0), *colors = nt + 0x3C0 + row;
  for (int i = 0; i < 33; i++) {
    uint32_t tile = names[column];
    const uint8_t *p = chr[tile >> 6] + (tile & 63) * 16 + fineY;
    const uint32_t *spread = n->spread[colors[column >> 2] >> (low | (column & 2)) & 3];
    uint32_t lo = p[0], hi = p[8];
    out[0] = spread[(hi & 0xF0) | lo >> 4] | copy;
    out[1] = spread[(hi & 15) << 4 | (lo & 15)] | copy;
    out += 2;
    if (++column == 32) {
      column = 0;
      nt = n->nt[which ^ 1]; names = nt + (v & 0x3E0); colors = nt + 0x3C0 + row;
    }
  }
}

static NES_HOT void drawSprites(const Nes *n, int line, uint8_t *px) {
  const uint8_t *list = n->sprList[line];
  for (int k = 0, count = n->sprCount[line]; k < count; k++) {
    const uint8_t *s = n->oam + list[k];
    Bits b = spriteBits(n, s, line - s[0] - 1);
    uint32_t all = b.lo | b.hi, x = s[3];
    if (x < 8 && !(n->mask & 4)) all &= 255 >> (8 - x);
    if (x > 248) all &= 255 << (x - 248);
    all &= 255;
    uint8_t color = n->palBank | 0x10 | (s[2] & 3) << 2;
    for (uint8_t *d = px + x; all; d++, all = all << 1 & 255, b.lo <<= 1, b.hi <<= 1) {
      if (!(all & 0x80) || *d & 0x30) continue;      // clear here, or an earlier sprite has this pixel
      if (s[2] & 0x20 && *d & 3) *d |= 0x20;
      else *d = color | (b.lo >> 7 & 1) | (b.hi >> 6 & 2);
    }
  }
  for (int k = 0, count = n->sprCount[line]; k < count; k++) {         // the marks must not make equal colors look different
    const uint8_t *s = n->oam + list[k];
    if (s[2] & 0x20) for (uint8_t *d = px + s[3], *stop = d + 8; d < stop && d < px + 256; d++) *d &= ~0x20;
  }
}

static NES_HOT void squeezeColumns(const uint8_t *s, uint8_t *d) {   // 256 to 224: the last two of each 8 become one
  for (uint8_t *stop = d + NES_W; d < stop; d += 7, s += 8) {
    uint8_t p = s[5], q = s[6];
    d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3]; d[4] = s[4]; d[5] = p;
    d[6] = q == p ? s[7] : q;
  }
}

static NES_HOT void squeezeLines(uint8_t *d, const uint8_t *next) {  // line `next` goes into line d; the line above d is already there
  for (int i = 0; i < NES_W; i += 4) {
    uint32_t a = *(uint32_t *)(d + i), b = *(const uint32_t *)(next + i), above = *(uint32_t *)(d + i - NES_W);
    if (a == b) continue;
    if (a == above) { *(uint32_t *)(d + i) = b; continue; }
    for (int k = i; k < i + 4; k++) if (d[k] == d[k - NES_W]) d[k] = next[k];
  }
}

static NES_HOT void drawLine(Nes *n, int line, uint8_t *px) {
  uint8_t *full = (uint8_t *)n->line;
  if (n->mask & SHOW_BG) {
    drawTiles(n, n->line);
    full += n->fineX;
    if (!(n->mask & 2)) memset(full, n->palBank, 8);
  } else memset(full, n->palBank, 256);
  if (n->mask & SHOW_SPRITES) drawSprites(n, line, full);
  line -= FIRST_LINE;
  uint8_t *d = px + (line - (line + 2) / 4) * NES_W;                 // lines 1 and 2 of each 4 share a place
  if (line % 4 != 2) squeezeColumns(full, d);
  else { squeezeColumns(full, n->spare); squeezeLines(d, n->spare); }
}

// ---------- Scroll address, moved on at the end of each line ----------
static NES_INLINE void nextLine(Nes *n) {
  uint32_t v = n->v;
  if ((v & 0x7000) != 0x7000) v += 0x1000;
  else {
    uint32_t row = v & 0x3E0;
    v &= 0x0C1F;
    if (row == 29 * 32) v ^= 0x800;
    else if (row != 31 * 32) v |= row + 32;
  }
  n->v = (v & 0x7BE0) | (n->t & 0x041F);
}
