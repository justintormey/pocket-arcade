// sync own.so ported.so frames game.nes [pictures-prefix [hex addresses to hold at a fixed value, such as random numbers]]
// Same buttons to own, ported and agnes, lined up by whole frames. Says where game memory (not the stack) and pictures first differ.
#include "tap.h"
#include "ref/ref.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
CoreLib load(const char *f) { void *h = dlopen(f, RTLD_NOW | RTLD_LOCAL); if (!h) exit(2); CoreLib l; void **p = (void **)&l; for (const char *s : {"lib_open", "lib_step", "lib_close", "lib_jammed", "lib_full", "lib_ram"}) *p++ = dlsym(h, s); return l; }
void pic(std::string f, const uint8_t *p) { FILE *o = fopen(f.c_str(), "wb"); fprintf(o, "P5 256 240 63\n"); fwrite(p, 1, 61440, o); fclose(o); }
int main(int c, char **v) {
  CoreLib l[2] = {load(v[1]), load(v[2])}; std::vector<uint8_t> rom; FILE *f = fopen(v[4], "rb"); for (int k; (k = fgetc(f)) != EOF;) rom.push_back(k); fclose(f);
  char e[100]; for (auto &x : l) if (!x.open(rom.data(), rom.size(), e, 100)) return puts(e);
  void *a = refOpen(rom.data(), rom.size()); int frames = atoi(v[3]), shown[3] = {}, pdiff[3] = {}, rdiff[3] = {}, drawn = 0; int early = getenv("EARLY") ? atoi(getenv("EARLY")) : 1, stop = getenv("STARTS") ? atoi(getenv("STARTS")) : 650;   // own gets its buttons this many frames sooner; no START after frame "stop"
  int lead[3] = {getenv("OWN") ? atoi(getenv("OWN")) : 1, 0, getenv("REF") ? atoi(getenv("REF")) : 1};     // frames each runs before the others start
  for (int i = 0; i < lead[0]; i++) l[0].step(0, 1); for (int i = 0; i < lead[2]; i++) refFrame(a, 0);
  srand(5); std::vector<uint8_t> pads; uint8_t held = 0;
  for (int i = 0; i < frames + 5; i++) { if (i % 10 == 0) held = i < 200 ? 0 : i % 100 == 0 && i < stop ? 8 : i % 20 ? 0 : 1 << (rand() % 4 + 4) | (rand() % 3 == 0) << (rand() % 2); pads.push_back(held); }
  for (int i = 0; i < frames; i++) {
    l[0].step(pads[i + early], 1); l[1].step(pads[i], 1); refFrame(a, pads[i]);
    const uint8_t *r[3] = {l[0].ram(), l[1].ram(), refRam(a)}, *s[3] = {l[0].full(), l[1].full(), refScreen(a)}; const char *names[] = {"own/ported", "agnes/ported", "agnes/own"}; int pr[3][2] = {{0, 1}, {2, 1}, {2, 0}};
    for (int k = 0; k < 3; k++) { const uint8_t *p = r[pr[k][0]], *q = r[pr[k][1]]; int n = 0, d = 0; for (int j = 0; j < 2048; j++) if (j < 0x100 || j >= 0x200) n += p[j] != q[j];
      for (int j = 6 * 256; j < 233 * 256; j++) d += s[pr[k][0]][j] != s[pr[k][1]][j]; pdiff[k] += d > 0; rdiff[k] += n > 0;
      if (i > 4 && d && ++shown[k] <= (getenv("SHOW") ? atoi(getenv("SHOW")) : 4)) { printf("frame %d %s: %d pixels, %d bytes:", i, names[k], d, n); for (int j = 0, m = 0; j < 2048 && m < 8; j++) if ((j < 0x100 || j >= 0x200) && p[j] != q[j]) { printf(" %03x:%02x/%02x", j, p[j], q[j]); m++; } puts("");
        if (c > 5 && d) { pic(std::string(v[5]) + "-f" + std::to_string(i) + "-" + std::to_string(k) + "a.ppm", s[pr[k][0]]); pic(std::string(v[5]) + "-f" + std::to_string(i) + "-" + std::to_string(k) + "b.ppm", s[pr[k][1]]); } } }
      for (int k = 6; k < c; k++) { int at = strtol(v[k], 0, 16); for (auto m : r) ((uint8_t *)m)[at] = 0x35 + at; }
    if (c > 5 && i % 500 == 499) for (int k = 0; k < 3; k++) pic(std::string(v[5]) + "-at" + std::to_string(i + 1) + "-" + std::to_string(k) + ".ppm", s[k]);
  }
  printf("%d frames. own/ported: %d pictures, %d memories differ. agnes/ported: %d, %d. agnes/own: %d, %d\n", frames, pdiff[0], rdiff[0], pdiff[1], rdiff[1], pdiff[2], rdiff[2]);
}
