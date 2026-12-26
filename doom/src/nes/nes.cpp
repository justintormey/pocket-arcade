// Plays NES files: cartridge types 0 to 4, no sound. Plain C++, tested by test/. How it works: README.md.
#include "nes.h"
#include "header.h"
#include <stdlib.h>
#include <string.h>

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("O2")                           // the board build asks for small code
#endif
#include "machine.h"
#include "cpu.h"
#include "ppu.h"

namespace {
const int OUT_W = NES_W;                             // 219 would be the exact shape, but then 5 columns would be lost
const uint32_t RATE = 600988, FRAME_COST = 10000000; // 60.0988 frames a second, for a clock in ms
const int MAX_BEHIND = 5;                            // frames to catch up in one go, then the game just runs slower
const int TAP_FRAMES = 2;                            // a quick tap lasts this long, so a game that looks once a frame sees it
const uint32_t SAVE_BLOCK = 4096, SAVE_QUIET = 1000, SAVE_LATEST = 20000;    // ms without a change, or at most this long
const uint16_t BOTH = PAD_START | PAD_SELECT, BUTTONS = PAD_A | PAD_B | PAD_START | PAD_SELECT;
enum Mode { PLAY, PAUSE, BROKEN };
enum : uint8_t { TEXT = 48, BOX = 49 };              // picture values no line ever uses

struct Game {
  Nes nes;
  uint32_t px[NES_W * NES_H / 4];
  uint16_t pal[256];
  uint32_t last, credit, secondAt;                   // credit: time not yet played, in FRAME_COST units
  uint16_t tapped, hidden;                           // hidden: held since it closed the pause picture
  int tapLeft;
  bool dirty, battery;                               // battery: the cartridge RAM is kept when the power is off
  uint8_t due;                                       // blocks being saved now, one a frame
  uint32_t changedAt, cleanAt;
  Mode mode;
  NesSpeed count, speed;
};
Game *g = nullptr;

// ---------- Colors ----------
const uint32_t COLORS[64] = {                        // worked out from the published NTSC signal levels
  0x585858, 0x0f0d97, 0x2f0194, 0x4c006d, 0x5d0032, 0x5b0500, 0x461500, 0x272900, 0x083a00, 0x004200, 0x004005, 0x00333f, 0x002077, 0, 0, 0,
  0xa4a4a4, 0x3735ff, 0x681ffa, 0x9315c3, 0xab186e, 0xa82819, 0x8b4100, 0x5d5f00, 0x2d7800, 0x0a8500, 0x008128, 0x006e80, 0x1052d1, 0, 0, 0,
  0xffffff, 0x8785ff, 0xbd6bff, 0xed5fff, 0xff62c4, 0xff7563, 0xe3931c, 0xb1b400, 0x7bcf01, 0x51dd27, 0x3bd975, 0x3ec4d7, 0x59a5ff, 0x414141, 0, 0,
  0xffffff, 0xcccbff, 0xe4c0ff, 0xf7baff, 0xffbce6, 0xffc4bd, 0xf4d19b, 0xdee088, 0xc7eb8b, 0xb4f1a0, 0xaaefc5, 0xabe7ef, 0xb8d9ff, 0xadadad, 0, 0};

uint16_t screenColor(const Nes *n, int i) {
  uint32_t c = COLORS[n->pals[i & 3 ? i : 0] & (n->mask & 1 ? 0x30 : 0x3F)];
  int r = c >> 16, gr = c >> 8 & 255, b = c & 255, tint = n->mask >> 5;
  if (tint) {                                        // the chosen colors stay, the others get darker
    if (!(tint & 1) || tint == 7) r = r * 3 / 4;
    if (!(tint & 2) || tint == 7) gr = gr * 3 / 4;
    if (!(tint & 4) || tint == 7) b = b * 3 / 4;
  }
  return (r & 0xF8) << 8 | (gr & 0xFC) << 3 | b >> 3;
}

// Colors changed part way down get a new copy of the palette, up to 4 in a picture.
void newColors(Nes *n, uint16_t *pal, bool first) {
  n->palDirty = false;
  if (first) n->palBank = 0;
  else if (n->palBank < 192) n->palBank += 64;
  for (int i = 0; i < 32; i++) pal[n->palBank + i] = screenColor(n, i);
  memcpy(pal + n->palBank + 32, pal + n->palBank, 32);               // 32-47: background with a hidden sprite behind it
}

// ---------- Cartridge ----------
void setPrg(Nes *n, int slot, uint32_t bank8k) {     // slot 0-3: 0x8000, 0xA000, 0xC000, 0xE000
  n->bank[4 + slot] = (uintptr_t)n->prgRom + (bank8k * 0x2000) % n->prgSize - (0x8000 + slot * 0x2000);
}
void setChr(Nes *n, int slot, uint32_t bank1k, int count) {
  const uint8_t *from = n->chrRam ? n->chrRam : n->chrRom;
  for (int i = 0; i < count; i++) n->chr[slot + i] = from + ((bank1k + i) * 0x400) % n->chrSize;
}
void setMirror(Nes *n, int a, int b, int c, int d) {
  const int want[] = {a, b, c, d};
  for (int i = 0; i < 4; i++) n->nt[i] = n->vram + (n->fourScreen ? i : want[i]) * 0x400;
}

void mapper1(Nes *n) {
  switch (n->control & 3) {
    case 0: setMirror(n, 0, 0, 0, 0); break;
    case 1: setMirror(n, 1, 1, 1, 1); break;
    case 2: setMirror(n, 0, 1, 0, 1); break;
    default: setMirror(n, 0, 0, 1, 1);
  }
  if (n->control & 16) { setChr(n, 0, n->chrA * 4, 4); setChr(n, 4, n->chrB * 4, 4); }
  else setChr(n, 0, (n->chrA & 30) * 4, 8);
  uint32_t half = n->prgSize > 0x40000 ? n->chrA & 16 : 0, bank = (n->prgBank & 15) | half, a = bank, b = bank;   // 16 KB each
  if (!(n->control & 8)) { a &= ~1u; b = a + 1; }
  else if (n->control & 4) { uint32_t last = n->prgSize / 0x4000 - 1; b = half | 15; if (b > last) b = last; }
  else a = half;
  setPrg(n, 0, a * 2); setPrg(n, 1, a * 2 + 1); setPrg(n, 2, b * 2); setPrg(n, 3, b * 2 + 1);
}

void mapper4(Nes *n) {
  int flip = n->sel & 0x80 ? 4 : 0;
  setChr(n, flip, n->reg[0] & 254, 2); setChr(n, flip + 2, n->reg[1] & 254, 2);
  for (int i = 0; i < 4; i++) setChr(n, (flip ^ 4) + i, n->reg[2 + i], 1);
  uint32_t last = n->prgSize / 0x2000 - 1;
  bool swap = n->sel & 0x40;
  setPrg(n, swap ? 2 : 0, n->reg[6]); setPrg(n, 1, n->reg[7]);
  setPrg(n, swap ? 0 : 2, last - 1); setPrg(n, 3, last);
}

void romWrite(Nes *n, uint32_t at, uint8_t v) {
  n->event = 1;                                      // the code that runs may have moved
  switch (n->mapper) {
    case 1:
      if (v & 0x80) { n->shiftN = n->shift = 0; n->control |= 12; mapper1(n); break; }
      n->shift |= (v & 1) << n->shiftN;
      if (++n->shiftN < 5) break;
      (at < 0xA000 ? n->control : at < 0xC000 ? n->chrA : at < 0xE000 ? n->chrB : n->prgBank) = n->shift;
      n->shiftN = n->shift = 0;
      mapper1(n);
      break;
    case 2: setPrg(n, 0, v * 2); setPrg(n, 1, v * 2 + 1); break;
    case 3: setChr(n, 0, v * 8, 8); break;
    case 4:
      switch ((at >> 12 & 6) | (at & 1)) {
        case 0: n->sel = v; mapper4(n); break;
        case 1: n->reg[n->sel & 7] = v; mapper4(n); break;
        case 2: if (v & 1) setMirror(n, 0, 0, 1, 1); else setMirror(n, 0, 1, 0, 1); break;
        case 4: n->irqLatch = v; break;
        case 5: n->irqReload = true; break;
        case 6: n->irqOn = false; n->irq &= ~IRQ_MAPPER; break;
        case 7: n->irqOn = true; break;
        default: break;                              // guards the cartridge RAM: not needed
      }
      break;
    default: break;
  }
}

NES_HOT void mapperLine(Nes *n) {                    // mapper 4 counts lines
  if (!n->irqCount || n->irqReload) { n->irqCount = n->irqLatch; n->irqReload = false; }
  else n->irqCount--;
  if (!n->irqCount && n->irqOn) n->irq |= IRQ_MAPPER;
}

// ---------- Sound registers: nothing is heard, but games look at what is still playing ----------
const uint8_t LENGTHS[32] = {10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14, 12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};
const uint16_t DMC_RATES[16] = {428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54};
const int HALF_FRAME = 14913 * 3;

int32_t dmcTime(const Nes *n) { return (n->dmcLen * 16 + 1) * 8 * DMC_RATES[n->dmcCtrl & 15] * 3; }
void countLengths(Nes *n) {
  for (int i = 0; i < 4; i++) if (n->length[i] && !(n->halt >> i & 1)) n->length[i]--;
}

void soundTick(Nes *n, int dots) {
  if ((n->apuLeft -= dots) <= 0) {                   // twice in each round
    countLengths(n);
    n->half = !n->half;
    if (!n->half && !(n->frameMode & 0xC0)) n->irq |= IRQ_APU;
    n->apuLeft += n->half && n->frameMode & 0x80 ? 22368 * 3 : HALF_FRAME;
  }
  if (n->dmcLeft > 0 && (n->dmcLeft -= dots) <= 0) {
    if (n->dmcCtrl & 0x40) n->dmcLeft += dmcTime(n);
    else if (n->dmcCtrl & 0x80) n->irq |= IRQ_DMC;
  }
}

void soundWrite(Nes *n, uint32_t at, uint8_t v) {
  int voice = (at & 31) >> 2;
  if (at < 0x4010) {
    if ((at & 3) == 0) n->halt = (n->halt & ~(1 << voice)) | (v >> (voice == 2 ? 7 : 5) & 1) << voice;
    if ((at & 3) == 3 && n->soundOn >> voice & 1) n->length[voice] = LENGTHS[v >> 3];
  } else if (at == 0x4010) { n->dmcCtrl = v; if (!(v & 0x80)) n->irq &= ~IRQ_DMC; }
  else if (at == 0x4013) n->dmcLen = v;
  else if (at == 0x4015) {
    n->soundOn = v;
    n->irq &= ~IRQ_DMC;
    for (int i = 0; i < 4; i++) if (!(v >> i & 1)) n->length[i] = 0;
    if (!(v & 16)) n->dmcLeft = 0;
    else if (n->dmcLeft <= 0) n->dmcLeft = dmcTime(n);
  } else if (at == 0x4017) {
    n->frameMode = v;
    n->half = false;
    n->apuLeft = HALF_FRAME;
    if (v & 0x80) countLengths(n);
    if (v & 0x40) n->irq &= ~IRQ_APU;
  }
}

// ---------- Picture registers ----------
NES_INLINE uint8_t *paletteAt(Nes *n, uint32_t at) { return n->pals + (at & 3 ? at & 31 : at & 15); }

uint8_t videoRead(Nes *n) {
  uint32_t at = n->v & 0x3FFF;
  n->v += n->ctrl & 4 ? 32 : 1;
  uint8_t was = n->readBuf;
  n->readBuf = at < 0x2000 ? n->chr[at >> 10][at & 0x3FF] : n->nt[at >> 10 & 3][at & 0x3FF];
  return at >= 0x3F00 ? *paletteAt(n, at) & (n->mask & 1 ? 0x30 : 0x3F) : was;
}

NES_HOT void videoWrite(Nes *n, uint8_t v) {
  uint32_t at = n->v & 0x3FFF;
  n->v += n->ctrl & 4 ? 32 : 1;
  if (at >= 0x3F00) { *paletteAt(n, at) = v & 0x3F; n->palDirty = true; }
  else if (at >= 0x2000) const_cast<uint8_t *>(n->nt[at >> 10 & 3])[at & 0x3FF] = v;
  else if (n->chrRam) const_cast<uint8_t *>(n->chr[at >> 10])[at & 0x3FF] = v;
}
}  // namespace

NES_HOT uint8_t ioRead(Nes *n, uint32_t at) {
  if (at < 0x4000) {
    switch (at & 7) {
      case 2: n->bus = n->seen = (n->status & 0xE0) | (n->bus & 0x1F); n->status &= 0x7F; n->second = 0; break;
      case 4: n->bus = n->oam[n->oamAt]; break;
      case 7: n->bus = videoRead(n); break;
      default: break;
    }
    return n->bus;
  }
  if (at == 0x4016) {
    if (n->strobe) n->padShift = n->pad;
    uint8_t bit = n->padShift & 1;
    n->padShift = n->padShift >> 1 | 0x80;           // after 8 buttons only ones
    return 0x40 | bit;
  }
  if (at == 0x4015) {
    uint8_t r = (n->dmcLeft > 0) << 4 | (n->irq & IRQ_APU ? 0x40 : 0) | (n->irq & IRQ_DMC ? 0x80 : 0);
    for (int i = 0; i < 4; i++) if (n->length[i]) r |= 1 << i;
    n->irq &= ~IRQ_APU;
    return r;
  }
  return at >> 8;                                    // nothing there: what was last on the wires
}

NES_HOT void ioWrite(Nes *n, uint32_t at, uint8_t v) {
  if (at >= 0x8000) { romWrite(n, at, v); return; }
  if (at >= 0x6000) {
    uint8_t &m = n->wram[at & 0x1FFF];
    if (m != v) { m = v; n->wrote = true; n->unsaved |= at & 0x1000 ? 2 : 1; }
    return;
  }
  if (at >= 0x4000) {
    if (at == 0x4014) {
      for (int i = 0; i < 256; i++) n->oam[(n->oamAt + i) & 255] = memRead(n, v << 8 | i);
      n->spritesDirty = true;
      n->steal += 513 * 3;
      n->event = 1;
    } else if (at == 0x4016) {
      if (n->strobe && !(v & 1)) n->padShift = n->pad;
      n->strobe = v & 1;
    } else if (at < 0x4018) soundWrite(n, at, v);
    return;
  }
  n->bus = v;
  switch (at & 7) {
    case 0:
      if (v & ~n->ctrl & 0x80 && n->status & 0x80) n->nmi = n->event = 1;
      if ((v ^ n->ctrl) & 32) n->spritesDirty = true;
      n->ctrl = v;
      n->t = (n->t & 0x73FF) | (v & 3) << 10;
      break;
    case 1:
      if ((v ^ n->mask) & 0xE1) n->palDirty = true;
      n->mask = v;
      break;
    case 3: n->oamAt = v; break;
    case 4: n->oam[n->oamAt++] = v; n->spritesDirty = true; break;
    case 5:
      if (!n->second) { n->t = (n->t & 0x7FE0) | v >> 3; n->fineX = v & 7; }
      else n->t = (n->t & 0x0C1F) | (v & 7) << 12 | (v & 0xF8) << 2;
      n->second ^= 1;
      break;
    case 6:
      if (!n->second) n->t = (n->t & 0xFF) | (v & 0x3F) << 8;
      else n->v = n->t = (n->t & 0x7F00) | v;
      n->second ^= 1;
      break;
    case 7: videoWrite(n, v); break;
    default: break;
  }
}

namespace {
// ---------- One frame ----------
// A line is drawn before its CPU time runs, so a change made during it shows from the next line on, as games expect.
// The CPU stops at dot 256, where the scroll moves on, and where sprite 0 hits. px null: nothing is drawn, all else is the same.
NES_HOT void runFrame(Nes *n, uint8_t *px, uint16_t *pal) {
  bool first = true;
  for (int line = 0; line < 240; line++) {
    int hit = -1;
    if (n->mask & SHOWN) {
      if (n->spritesDirty) findSprites(n);
      if (line >= n->overLine) n->status |= 0x20;
      hit = spriteZeroHit(n, line);
    }
    if (px && line >= FIRST_LINE && line <= LAST_LINE) {
      if (first || n->palDirty) { newColors(n, pal, first); first = false; }
      drawLine(n, line, px);
    }
    if (hit >= 0) { cpuRun(n, hit); n->status |= 0x40; }
    else hit = 0;
    cpuRun(n, 256 - hit);
    if (n->mask & SHOWN) {
      nextLine(n);
      if (n->mapper == 4) mapperLine(n);
    }
    cpuRun(n, 85);
    soundTick(n, 341);
  }
  cpuRun(n, 341);
  n->status |= 0x80;
  if (n->ctrl & 0x80) n->nmi = 1;
  for (int line = 241; line < 261; line++) { cpuRun(n, 341); soundTick(n, 341); }
  n->status &= 0x1F;
  cpuRun(n, 256);
  n->odd = !n->odd;
  if (n->mask & SHOWN) {
    n->v = n->t & 0x7FFF;
    if (n->mapper == 4) mapperLine(n);
    cpuRun(n, n->odd ? 84 : 85);
  } else cpuRun(n, 85);
  soundTick(n, 682);
}

// ---------- Saved games ----------
bool saveOne() {                                     // one block, since flash is slow; false: nothing left, or it failed
  if (!g->battery || !g->nes.unsaved) return false;
  int b = (g->due ? g->due : g->nes.unsaved) & 1 ? 0 : 1;
  host_save_write(g->nes.wram + b * SAVE_BLOCK, SAVE_BLOCK, b * SAVE_BLOCK);
  if (!host_save_ok()) return false;
  g->nes.unsaved &= ~(1 << b); g->due &= ~(1 << b);
  return true;
}

void saveNow(uint32_t ms) {                          // when the game has stopped writing, or now and then if it never stops
  Nes *n = &g->nes;
  if (n->wrote) { n->wrote = false; g->changedAt = ms; }
  if (!n->unsaved) g->cleanAt = ms;
  else if (!g->due && (ms - g->changedAt >= SAVE_QUIET || ms - g->cleanAt >= SAVE_LATEST)) { g->due = n->unsaved; g->cleanAt = ms; }
  if (g->due && !saveOne()) { g->due = 0; g->changedAt = ms; }     // failed: try again later
}

// ---------- Words on the picture ----------
const char LETTERS[] = "ADEGHIMNOPRSTU";
const uint8_t GLYPHS[][7] = {                        // 5 wide, top row first
  {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 17, 17, 17, 30}, {31, 16, 16, 30, 16, 16, 31}, {14, 17, 16, 23, 17, 17, 15},
  {17, 17, 17, 31, 17, 17, 17}, {14, 4, 4, 4, 4, 4, 14}, {17, 27, 21, 21, 17, 17, 17}, {17, 25, 21, 19, 17, 17, 17},
  {14, 17, 17, 17, 17, 17, 14}, {30, 17, 17, 30, 16, 16, 16}, {30, 17, 17, 30, 20, 18, 17}, {15, 16, 16, 14, 1, 1, 30},
  {31, 4, 4, 4, 4, 4, 4}, {17, 17, 17, 17, 17, 17, 14}};

void words(const char *s, int y, int size) {         // centered
  uint8_t *px = (uint8_t *)g->px;
  int x = (NES_W - ((int)strlen(s) * 6 - 1) * size) / 2;
  for (; *s; s++, x += 6 * size) {
    const char *l = strchr(LETTERS, *s);
    if (!l) continue;
    for (int j = 0; j < 7 * size; j++)
      for (int i = 0; i < 5 * size; i++)
        if (GLYPHS[l - LETTERS][j / size] >> (4 - i / size) & 1) px[(y + j) * NES_W + x + i] = TEXT;
  }
}

void notice(int top, int bottom) {                   // the game goes dark behind a box
  for (auto &c : g->pal) c = c >> 1 & 0x7BEF;
  g->pal[TEXT] = 0xFFFF;
  g->pal[BOX] = 0x0008;
  memset((uint8_t *)g->px + top * NES_W, BOX, (bottom - top) * NES_W);
}

// ---------- What the board calls ----------
void stop() {
  if (!g) return;
  while (saveOne()) {}
  free(g->nes.chrRam);
  free(g);
  g = nullptr;
}

bool start(uint32_t, char *err, int errLen) {
  stop();
  char title[17];
  uint32_t len = 0;
  const uint8_t *rom = host_rom(&len);
  if (!rom) { snprintf(err, errLen, "No game is loaded. Send one from the phone."); return false; }
  if (!nesHeaderOk(rom, len, title, err, errLen)) return false;
  g = (Game *)calloc(1, sizeof(Game));
  NesHeader h = nesHeaderRead(rom);
  if (g && !h.chr) g->nes.chrRam = (uint8_t *)calloc(1, 0x2000);
  if (!g || (!h.chr && !g->nes.chrRam)) { stop(); snprintf(err, errLen, "Not enough memory for this game."); return false; }

  Nes *n = &g->nes;
  n->mapper = h.mapper;
  n->prgRom = rom + 16; n->prgSize = h.prg;
  n->chrRom = n->prgRom + h.prg; n->chrSize = h.chr ? h.chr : 0x2000;
  n->fourScreen = h.fourScreen;
  n->bank[3] = (uintptr_t)n->wram - 0x6000;
  g->battery = h.battery;
  if (h.battery) host_save_read(n->wram, sizeof n->wram);
  uint32_t last = h.prg / 0x2000 - 2;                // the last 16 KB
  setPrg(n, 0, 0); setPrg(n, 1, 1); setPrg(n, 2, last); setPrg(n, 3, last + 1);
  setChr(n, 0, 0, 8);
  if (h.vertical) setMirror(n, 0, 1, 0, 1); else setMirror(n, 0, 0, 1, 1);
  if (h.mapper == 1) { n->control = 15; mapper1(n); }
  if (h.mapper == 4) { n->reg[2] = 4; n->reg[3] = 5; n->reg[4] = 6; n->reg[5] = 7; n->reg[1] = 2; n->reg[7] = 1; mapper4(n); }
  for (int c = 0; c < 4; c++)
    for (int i = 0; i < 256; i++)
      for (int k = 0; k < 4; k++) {
        uint32_t two = (i >> (3 - k) & 1) | (i >> (7 - k) & 1) << 1;
        if (two) n->spread[c][i] |= (two | c << 2) << (k * 8);
      }
  n->p = 0x24; n->sp = 0xFD;
  n->pc = memRead(n, 0xFFFC) | memRead(n, 0xFFFD) << 8;
  n->apuLeft = HALF_FRAME;
  n->spritesDirty = true;
  g->credit = FRAME_COST;                            // something to see at once
  return true;
}

void pause() {
  if (!g || g->mode != PLAY) return;
  g->mode = PAUSE;
  g->dirty = true;
  g->tapped = 0;
  notice(54, 118);
  words("PAUSED", 64, 3);
  words("PRESS START", 94, 2);
  while (saveOne()) {}                               // the board may be switched off next
}

void setPad(uint16_t held) {
  if ((held & (PAD_LEFT | PAD_RIGHT)) == (PAD_LEFT | PAD_RIGHT)) held &= ~(PAD_LEFT | PAD_RIGHT);
  if ((held & (PAD_UP | PAD_DOWN)) == (PAD_UP | PAD_DOWN)) held &= ~(PAD_UP | PAD_DOWN);
  g->nes.pad = (held & 15) | (held & PAD_UP ? 16 : 0) | (held & PAD_DOWN ? 32 : 0) | (held & PAD_LEFT ? 64 : 0) | (held & PAD_RIGHT ? 128 : 0);
}

void run(const Pad &pad, uint32_t ms, uint32_t dt) {
  if (dt > 1000) dt = 1000;
  g->credit += dt * RATE;
  if (g->credit > (MAX_BEHIND + 2u) * FRAME_COST) g->credit = (MAX_BEHIND + 2) * FRAME_COST;     // up to 2 are left over from the odd steps below
  int due = g->credit / FRAME_COST;
  if (due > MAX_BEHIND) due = MAX_BEHIND;
  if (due && due % 2 == 0) due--;                    // odd steps, or things that blink every other frame would vanish
  g->credit -= due * FRAME_COST;

  g->hidden &= pad.held & ~pad.pressed;
  if (pad.pressed) { g->tapped |= pad.pressed; g->tapLeft = TAP_FRAMES; }
  for (int i = 0; i < due && !g->nes.jam; i++) {
    setPad((pad.held & ~g->hidden) | g->tapped);
    if (g->tapLeft && !--g->tapLeft) g->tapped = 0;
    nesStep(i == due - 1);                           // only the last one is seen
  }
  if (g->nes.jam) {
    g->mode = BROKEN;
    notice(38, 134);
    words("THIS GAME", 48, 2);
    words("STOPPED", 70, 2);
    words("USE THE MENU", 108, 2);
    g->dirty = true;
  }
  if (g->battery) saveNow(ms);
}

bool frame(const Pad &pad, uint32_t ms, Frame *out) {
  if (!g) return false;
  uint32_t dt = ms - g->last;
  g->last = ms;
  uint16_t down = (pad.held & ~g->hidden) | pad.pressed;
  if (g->mode == PLAY && pad.pressed & BOTH && (down & BOTH) == BOTH) pause();
  else if (g->mode == PLAY) run(pad, ms, dt);
  else if (g->mode == PAUSE && pad.pressed & (PAD_START | PAD_A)) {
    g->mode = PLAY;
    g->hidden = (pad.held | pad.pressed) & BUTTONS;  // the game must not see the press that brought it back
    g->credit = FRAME_COST;
    run({pad.held, 0, false, 0}, ms, 0);
  }
  if (ms - g->secondAt >= 1000) {
    int took = ms - g->secondAt;
    g->speed = {(g->count.game * 1000 + took / 2) / took, (g->count.drawn * 1000 + took / 2) / took};
    g->count = {0, 0};
    g->secondAt = ms;
  }
  *out = {(uint8_t *)g->px, NES_W, NES_H, OUT_W, g->pal};
  bool draw = g->dirty;
  g->dirty = false;
  return draw;
}

void state(GameState *s) {
  *s = {!g || g->mode == BROKEN ? "over" : g->mode == PAUSE ? "pause" : "play", 0, 0, 1, 0};
}
}  // namespace

void nesStep(bool draw) {
  runFrame(&g->nes, draw ? (uint8_t *)g->px : nullptr, g->pal);
  g->count.game++;
  if (draw) { g->count.drawn++; g->dirty = true; }
}
NesSpeed nesSpeed() { return g ? g->speed : NesSpeed{0, 0}; }

const GameApi nesApi = {"nes", start, frame, pause, state, stop};
