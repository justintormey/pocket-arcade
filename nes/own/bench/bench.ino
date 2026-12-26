// How fast is the NES code on the board? No Wi-Fi, no display. Prints the same table over and over on the serial line.
// Built by build.sh, which puts the game code and our two test games (roms.h) next to it.
#include <esp_partition.h>
#include "src/nes/nes.h"
#include "src/nes/header.h"
#include "roms.h"

const uint8_t *romAt;
uint32_t romLen, now;
const uint8_t *host_rom(uint32_t *len) { *len = romLen; return romAt; }

const int FRAMES = 120;
void measure(const char *name, const char *what) {
  uint32_t us[2], worst[2] = {0, 0};
  for (int draw = 0; draw < 2; draw++) {
    us[draw] = 0;
    for (int i = 0; i < FRAMES; i++) {
      uint32_t t = micros();
      nesStep(draw);
      t = micros() - t;
      us[draw] += t;
      worst[draw] = max(worst[draw], t);
    }
    us[draw] /= FRAMES;
    delay(20);
  }
  // In a second of 60.1 game frames, how many could be drawn if the CPU did nothing else.
  int drawn = us[1] > us[0] ? (1e6 - 60.1 * us[0]) / (us[1] - us[0]) : 0;
  Serial.printf("%-6s %-9s not drawn %5u us (worst %5u)  drawn %5u us (worst %5u)  room for %d drawn a second\n",
    name, what, (unsigned)us[0], (unsigned)worst[0], (unsigned)us[1], (unsigned)worst[1], constrain(drawn, 0, 60));
}

void press(uint16_t button) {                        // half a second with a button pressed at the start
  Frame f;
  for (int i = 0; i < 30; i++) nesApi.frame({(uint16_t)(i < 6 ? button : 0), (uint16_t)(i ? 0 : button), false, 0}, now += 17, &f);
  delay(5);
}

void bench(const char *name, const uint8_t *at, uint32_t len, bool real) {
  char err[80];
  romAt = at; romLen = len;
  uint32_t before = ESP.getFreeHeap();
  if (!nesApi.start(1, err, sizeof err)) { Serial.printf("%-6s %s\n", name, err); return; }
  uint32_t used = before - ESP.getFreeHeap();
  for (int i = 0; i < 4; i++) press(0);
  measure(name, real ? "title" : "");
  if (real) {                                        // 5: with 6, one game this was tried with stood paused
    for (int i = 0; i < 5; i++) { press(PAD_START); press(0); }
    measure(name, "after START");
  }
  GameState s;
  nesApi.state(&s);
  nesApi.stop();
  Serial.printf("%-6s heap used %u, given back %s, state %s\n", name, (unsigned)used, ESP.getFreeHeap() == before ? "all" : "NOT ALL", s.state);
}

void setup() { Serial.begin(115200); }

void loop() {
  Serial.printf("\nNES bench, %u MHz, heap free %u\n", (unsigned)ESP.getCpuFreqMHz(), (unsigned)ESP.getFreeHeap());
  bench("light", LIGHT, sizeof LIGHT, false);
  bench("heavy", HEAVY, sizeof HEAVY, false);
  const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, "rom");
  const void *map;
  esp_partition_mmap_handle_t handle;
  if (p && esp_partition_mmap(p, 0, p->size, ESP_PARTITION_MMAP_DATA, &map, &handle) == ESP_OK) {
    char title[17], err[80];
    if (nesHeaderOk((const uint8_t *)map, p->size, title, err, sizeof err)) bench("rom", (const uint8_t *)map, p->size, true);
    else Serial.printf("rom    none to test: %s\n", err);
    esp_partition_munmap(handle);
  } else Serial.println("rom    no such partition");
  delay(3000);
}
