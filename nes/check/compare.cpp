// compare own.so ported.so frames game.nes [pictures-prefix] : the same buttons into both cores (and agnes when it can), full pictures compared
#include "tap.h"
#include "ref/ref.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <vector>
#include <algorithm>
#include <string.h>
using std::vector; typedef vector<uint8_t> Bytes;
const int SIZE = 256 * 240, FROM = 6 * 256, TO = 233 * 256;       // both cores show lines 6 to 232
CoreLib load(const char *f) {
  void *h = dlopen(f, RTLD_NOW | RTLD_LOCAL); if (!h) { puts(dlerror()); exit(2); }
  CoreLib l; void **p = (void **)&l; for (const char *s : {"lib_open", "lib_step", "lib_close", "lib_jammed", "lib_full", "lib_ram"}) *p++ = dlsym(h, s);
  return l;
}
Bytes rom; int frames; vector<uint8_t> pads;
uint8_t pad(int i) { return i < 0 || i >= (int)pads.size() ? 0 : pads[i]; }
vector<Bytes> play(CoreLib *l, int shift) {
  vector<Bytes> out; char err[100] = "";
  if (l) {
    if (!l->open(rom.data(), rom.size(), err, 100)) { printf("  refused: %s\n", err); return out; }
    for (int i = 0; i < frames; i++) { l->step(pad(i + shift), 1); out.emplace_back(l->full(), l->full() + SIZE); }
    if (l->jammed()) puts("  CPU stopped");
    l->close();
  } else {
    void *a = refOpen(rom.data(), rom.size()); if (!a) return out;
    for (int i = 0; i < frames; i++) { refFrame(a, pad(i + shift)); out.emplace_back(refScreen(a), refScreen(a) + SIZE); }
    refClose(a);
  }
  return out;
}
int diff(const Bytes &a, const Bytes &b) { int n = 0; if (!memcmp(&a[FROM], &b[FROM], TO - FROM)) return 0; for (int i = FROM; i < TO; i++) n += a[i] != b[i]; return n; }
struct Best { int same = -1, at = 0, shift = 0; vector<Bytes> run; };
Best match(const vector<Bytes> &want, CoreLib *l) {
  Best b;
  for (int shift = -3; shift <= 3; shift++) {
    auto run = play(l, shift); if (run.empty()) break;
    for (int at = -4; at <= 4; at++) {
      int same = 0; for (int i = 10; i < frames - 10; i++) same += !memcmp(&want[i][FROM], &run[i + at][FROM], TO - FROM);
      if (same > b.same) { b.same = same; b.at = at; b.shift = shift; b.run = run; }
    }
  }
  return b;
}
void ppm(const std::string &f, const Bytes &a) { FILE *o = fopen(f.c_str(), "wb"); fprintf(o, "P5 256 240 63\n"); fwrite(a.data(), 1, SIZE, o); fclose(o); }
void report(const char *name, const vector<Bytes> &want, const Best &b, const char *pics, const char *tag) {
  if (b.run.empty()) { printf("  %s: not possible\n", name); return; }
  int most = 0, worst = -1, first = -1, small = 0; 
  for (int i = 10; i < frames - 10; i++) { int d = diff(want[i], b.run[i + b.at]); if (d && first < 0) first = i; if (d && d <= 256) small++; if (d > most) { most = d; worst = i; } }
  printf("  %s: %d of %d frames the same (offset %d, buttons %d); first other frame %d, most pixels %d in frame %d, %d frames differ by <=256\n", name, b.same, frames - 20, b.at, b.shift, first, most, worst, small);
  if (pics && worst >= 0) { std::string p = std::string(pics) + tag; ppm(p + "-a.ppm", want[worst]); ppm(p + "-b.ppm", b.run[worst + b.at]); if (first != worst) { ppm(p + "-first-a.ppm", want[first]); ppm(p + "-first-b.ppm", b.run[first + b.at]); } }
}
int main(int c, char **v) {
  CoreLib own = load(v[1]), ported = load(v[2]); frames = atoi(v[3]);
  FILE *f = fopen(v[4], "rb"); if (!f) return 2; for (int k; (k = fgetc(f)) != EOF;) rom.push_back(k); fclose(f);
  srand(5); uint8_t held = 0;                          // START now and then, otherwise random buttons held for a while
  for (int i = 0; i < frames; i++) { if (i % 12 == 0) held = i < 100 ? 0 : i % 96 == 0 && i < 1100 ? 8 : rand() % 3 ? 1 << (rand() % 4 + 4) | (rand() % 3 == 0) << (rand() % 2) : 0; if (i % 12 == 6 && held < 16) held = 0; pads.push_back(held); }
  printf("%s\n", strrchr(v[4], '/') + 1);
  auto base = play(&ported, 0); if (base.empty()) return 1;
  const char *pics = c > 5 ? v[5] : nullptr;
  Best o = match(base, &own); report("own against ported", base, o, pics, "-op");
  { Best r = match(base, nullptr); report("agnes against ported", base, r, pics, "-rp"); if (!o.run.empty()) { Best r2 = match(o.run, nullptr); report("agnes against own", o.run, r2, pics, "-ro"); } }
}
