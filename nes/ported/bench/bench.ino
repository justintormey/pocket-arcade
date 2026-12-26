// How fast is the NES core on the board? No Wi-Fi, no display: only the core, timed, over serial at 115200.
// Build it with build.sh. Flashing it replaces the arcade app, but not the Doom data, the saves or the game sent from the phone.
#include <esp_heap_caps.h>
#include <esp_partition.h>
#include "roms.h"
#include "src/nes/core.h"
#include "src/nes/header.h"

const int WARM_UP = 300, FRAMES = 300;               // the games need a moment to get past their empty first screen

const uint8_t *stored = nullptr;                     // the game in the "rom" partition, if there is a good one
char title[17], err[80] = "no partition named rom";

void findStored() {
  const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, "rom");
  if (!p) return;
  esp_partition_mmap_handle_t handle;
  const void *at;
  if (esp_partition_mmap(p, 0, p->size, ESP_PARTITION_MMAP_DATA, &at, &handle) != ESP_OK) { strcpy(err, "could not map it"); return; }
  // The partition does not say how long the file is, so this only knows that it fits
  if (nesHeaderOk((const uint8_t *)at, p->size, title, err, sizeof err)) stored = (const uint8_t *)at;
}

// Average and slowest frame in microseconds. START is tapped now and then, to get a stored game past its title.
void timed(Nes &n, uint8_t *px, const char *what) {
  uint32_t sum = 0, most = 0;
  for (int i = 0; i < FRAMES; i++) {
    uint32_t t = micros();
    nesFrame(n, i % 100 < 4 ? 8 : 0, px);
    t = micros() - t;
    sum += t;
    if (t > most) most = t;
  }
  Serial.printf("  %-9s %6lu us a frame, slowest %6lu\n", what, (unsigned long)(sum / FRAMES), (unsigned long)most);
  delay(10);
}

void bench(const char *name, const uint8_t *rom) {
  uint32_t before = ESP.getFreeHeap();
  uint8_t *px = (uint8_t *)calloc(NES_W, NES_H);
  Nes *n = px ? nesOpen(rom) : nullptr;
  if (!n) { Serial.printf("%s: not enough memory\n", name); free(px); return; }
  Serial.printf("%s: heap used %lu, left %lu\n", name, (unsigned long)(before - ESP.getFreeHeap()), (unsigned long)ESP.getFreeHeap());
  for (int i = 0; i < WARM_UP; i++) { nesFrame(*n, i % 100 < 4 ? 8 : 0, nullptr); if (i % 50 == 0) delay(1); }
  timed(*n, px, "drawn");
  timed(*n, nullptr, "not drawn");
  if (n->jammed) Serial.println("  the game stopped, so these numbers mean nothing");
  nesClose(n);
  free(px);
}

void setup() {
  Serial.begin(115200);
  findStored();
}

void loop() {                                        // again and again, so it does not matter when the serial monitor opens
  Serial.printf("\nNES bench, %lu MHz. 60.1 frames a second leaves 16639 us a frame.\n", (unsigned long)getCpuFrequencyMhz());
  bench("light", LIGHT_ROM);
  bench("heavy", HEAVY_ROM);
  if (stored) bench("stored game", stored);
  else Serial.printf("stored game: none (%s)\n", err);
  delay(5000);
}
