// Is this a Game Boy file we can play? Pure, so the board can ask before it erases anything.
#pragma once
#include <stdint.h>
#include <stdio.h>

const uint32_t GB_HEADER = 0x150, GB_ROM_MAX = 1048576;

inline uint32_t gbHeaderRomSize(const uint8_t *h) { return h[0x148] <= 8 ? 32768u << h[0x148] : 0; }

// Cartridge RAM bytes. MBC2 has 512 half-bytes inside the chip and says 0 in the header.
inline uint32_t gbHeaderRamSize(const uint8_t *h) {
  static const uint32_t size[] = {0, 2048, 8192, 32768, 131072, 65536};
  if (h[0x147] == 5 || h[0x147] == 6) return 512;
  return h[0x149] < 6 ? size[h[0x149]] : 0;
}

inline bool gbHeaderBattery(const uint8_t *h) {
  switch (h[0x147]) { case 3: case 6: case 9: case 0xF: case 0x10: case 0x13: case 0x1B: case 0x1E: return true; }
  return false;
}

// h: the first 0x150 bytes. len: the length of the whole file. title17: 17 bytes, always filled.
inline bool gbHeaderOk(const uint8_t *h, uint32_t len, char *title17, char *err, int errLen) {
  auto no = [&](const char *why) { if (err && errLen > 0) snprintf(err, errLen, "%s", why); return false; };
  title17[0] = 0;
  if (len < GB_HEADER) return no("This is not a Game Boy or NES game.");
  uint8_t sum = 0;
  for (int i = 0x134; i < 0x14D; i++) sum = sum - h[i] - 1;
  if (h[0x104] != 0xCE || h[0x105] != 0xED || h[0x106] != 0x66 || h[0x107] != 0x66 || sum != h[0x14D])
    return no("This is not a Game Boy or NES game.");
  // Title: 16 letters, or fewer on newer games, which keep a maker code and flags at the end.
  int n = 0, max = h[0x143] & 0x80 ? 11 : 16;
  for (int i = 0; i < max && h[0x134 + i]; i++) {
    uint8_t c = h[0x134 + i];
    title17[n++] = c >= 32 && c < 127 && c != '"' && c != '\\' ? c : ' ';   // safe inside JSON
  }
  while (n && title17[n - 1] == ' ') n--;
  title17[n] = 0;
  if (!n) snprintf(title17, 17, "Game");

  if (h[0x143] == 0xC0) return no("This game needs a Game Boy Color.");
  uint8_t t = h[0x147];
  bool known = t <= 3 || t == 5 || t == 6 || t == 8 || t == 9 || (t >= 0xF && t <= 0x13) || (t >= 0x19 && t <= 0x1E);
  if (!known) return no("This game needs a special cartridge that will not work here.");
  uint32_t rom = gbHeaderRomSize(h);
  if (!rom) return no("This is not a Game Boy or NES game.");
  if (rom > GB_ROM_MAX || len > GB_ROM_MAX) return no("This game is too big. The limit is 1 MB.");
  if (len < rom) return no("Part of this file is missing.");
  if (gbHeaderRamSize(h) > 32768) return no("This game saves too much to fit here.");
  return true;
}
