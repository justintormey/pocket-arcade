// Runs an NES file and saves pictures as the board's screen would show them (320x172).
//   play game.nes out-prefix "60 START 70 - 200 LEFT+A 210 -" 100 200 ...
// The script says what is held from each frame on ("-" is nothing). The numbers after it are the frames to save.
#include "../../doom/src/nes/nes.h"
#include <map>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <string.h>
#include <vector>

static std::vector<uint8_t> rom;
const uint8_t *host_rom(uint32_t *len) { *len = rom.size(); return rom.data(); }

int main(int argc, char **argv) {
  if (argc < 5) return 2;
  FILE *f = fopen(argv[1], "rb");
  if (!f) return 2;
  for (int c; (c = fgetc(f)) != EOF;) rom.push_back(c);
  fclose(f);
  const std::map<std::string, int> names = {{"A", 1}, {"B", 2}, {"SELECT", 4}, {"START", 8}, {"RIGHT", 16}, {"LEFT", 32}, {"UP", 64}, {"DOWN", 128}};
  std::map<int, int> script;
  char *at = argv[3];
  for (int n, used; sscanf(at, "%d%n", &n, &used) == 1;) {
    char word[64];
    at += used;
    sscanf(at, "%63s%n", word, &used);
    at += used;
    int held = 0;
    for (char *w = strtok(word, "+"); w; w = strtok(nullptr, "+")) if (names.count(w)) held |= names.at(w);
    script[n] = held;
  }
  char err[80];
  if (!nesApi.start(1, err, sizeof err)) { puts(err); return 1; }
  int held = 0, last = atoi(argv[argc - 1]);
  for (int i = 0; i <= last; i++) {
    Pad p{0, 0, false, 0};
    if (script.count(i)) { p.pressed = script[i] & ~held; held = script[i]; }
    p.held = held;
    Frame out;
    nesApi.frame(p, 1000 + i * 1000 / 60, &out);
    for (int k = 4; k < argc; k++) if (atoi(argv[k]) == i) {
      FILE *o = fopen((std::string(argv[2]) + "-" + argv[k] + ".ppm").c_str(), "wb");
      fprintf(o, "P6 320 172 255\n");
      for (int y = 0; y < 172; y++) for (int x = 0; x < 320; x++) {
        int in = x - (320 - out.outW) / 2;
        uint16_t c = in < 0 || in >= out.outW ? 0 : out.pal[out.px[y * out.h / 172 * out.w + in * out.w / out.outW]];
        fputc((c >> 11) * 255 / 31, o); fputc((c >> 5 & 63) * 255 / 63, o); fputc((c & 31) * 255 / 31, o);
      }
      fclose(o);
    }
  }
  GameState s;
  nesApi.state(&s);
  puts(s.state);
  nesApi.stop();
}
