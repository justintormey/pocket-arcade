// Is this an NES file we can play? Pure, so the board can ask before it erases anything.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

const uint32_t NES_HEADER = 16, NES_ROM_MAX = 1048576;

// h: the first 16 bytes. len: the length of the whole file. title: 17 bytes, always filled (these files hold no name).
inline bool nesHeaderOk(const uint8_t *h, uint32_t len, char *title, char *err, int errLen) {
  auto no = [&](const char *why) { if (err && errLen > 0) snprintf(err, errLen, "%s", why); return false; };
  snprintf(title, 17, "NES game");
  if (len < NES_HEADER || memcmp(h, "NES\x1A", 4)) return no("This is not an NES game.");
  if (len > NES_ROM_MAX) return no("This game is too big. The limit is 1 MB.");
  bool v2 = (h[7] & 0x0C) == 0x08;
  // Old tools left letters in the last bytes; then the upper half of the mapper number is junk too.
  bool junk = !v2 && (h[12] | h[13] | h[14] | h[15]);
  int mapper = h[6] >> 4 | (junk ? 0 : h[7] & 0xF0);
  if (mapper > 4 || (v2 && h[8] & 0x0F) || (!junk && h[7] & 3))   // the last: arcade boards
    return no("This game needs a special cartridge that will not work here.");
  if (h[6] & 4) return no("This game file has been changed in a way that will not work here.");
  if (v2 && h[9]) return no("This game is too big. The limit is 1 MB.");
  if (!h[4]) return no("This is not an NES game.");
  if (len < NES_HEADER + h[4] * 16384u + h[5] * 8192u) return no("Part of this file is missing.");
  return true;
}
