// Is this an NES file we can play? Pure, so the board, the core and the tests share it.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

struct NesHeader { int mapper; uint32_t prg, chr; bool vertical, fourScreen, battery; };   // sizes in bytes; the game data follows the 16 byte header

inline bool nesFile(const uint8_t *h, uint32_t len) { return h && len >= 16 && !memcmp(h, "NES\x1a", 4); }

inline NesHeader nesHeaderRead(const uint8_t *h) {
  bool nes2 = (h[7] & 0x0C) == 8, junk = !nes2 && (h[12] | h[13] | h[14] | h[15]);   // old tools wrote their name over bytes 7 to 15
  return {(junk ? 0 : h[7] & 0xF0) | h[6] >> 4 | (nes2 ? (h[8] & 15) << 8 : 0),
          (h[4] | (nes2 ? (h[9] & 15) << 8 : 0)) * 16384u, (h[5] | (nes2 ? (h[9] >> 4) << 8 : 0)) * 8192u,
          (h[6] & 1) != 0, (h[6] & 8) != 0, (h[6] & 2) != 0};
}

// h: at least the first 16 bytes (fewer only if len is less); len: size of the whole file. title gets up to 16 letters and a 0; err only on false.
inline bool nesHeaderOk(const uint8_t *h, uint32_t len, char *title, char *err, int errLen) {
  auto no = [&](const char *why) { if (err && errLen > 0) snprintf(err, errLen, "%s", why); return false; };
  title[0] = 0;
  if (!nesFile(h, len)) return no("This is not a Game Boy or NES game.");
  if (len > 1048576) return no("This game is too big. The limit is 1 MB.");
  NesHeader n = nesHeaderRead(h);
  bool nes2 = (h[7] & 0x0C) == 8, tail = h[12] | h[13] | h[14] | h[15];
  if (h[7] & 3 && (nes2 || !tail)) return no("This is an arcade version. Only home NES games work.");
  if (h[6] & 4) return no("This file has extra data added at the front, so it can't be played.");
  if (n.mapper > 4) {
    if (err && errLen > 0) snprintf(err, errLen, "This game uses cartridge type %d. Only types 0 to 4 work.", n.mapper);
    return false;
  }
  auto ram = [](int x) { return x ? 64u << x : 0; };
  if (n.mapper == 1 && (nes2 ? ram(h[10] & 15) + ram(h[10] >> 4) > 8192 : !tail && h[8] > 1)) return no("This game saves too much to fit here.");
  if (!n.prg) return no("This file is damaged: it has no game in it.");
  if (16 + n.prg + n.chr > len) return no("Part of this file is missing.");
  strcpy(title, "NES GAME");                         // NES files do not hold a name
  return true;
}
