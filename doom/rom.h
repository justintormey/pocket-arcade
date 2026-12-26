// What stays on the board when the power is off: the loaded game, its saves and the high scores.
#pragma once
#include <Preferences.h>
#include <esp_partition.h>
#include <esp_rom_crc.h>
#include "src/game.h"
#include "src/gb/header.h"
#include "src/nes/header.h"

const uint32_t SECTOR = 4096, SAVE_SLOT = 32768;
const uint32_t SPARE = 0x4CF000;                 // the last sector of the wad partition; the Doom data ends before it
struct Rom { uint32_t len, crc; char title[17]; } rom;      // len 0: no game loaded. The bytes are a Game Boy or an NES file, told apart by how they begin. Stored only after a whole checked upload
struct Saves { uint32_t crc[2]; uint32_t last; } saves;     // which ROM each slot belongs to; the last two games keep their saves
struct Redo { uint32_t at, crc; };                         // the last save block: where it goes, and what the spare sector holds
const void *romMap = nullptr;
esp_partition_mmap_handle_t romHandle;

const esp_partition_t *part(int sub) { return esp_partition_find_first((esp_partition_type_t)66, (esp_partition_subtype_t)sub, nullptr); }
const esp_partition_t *savePart() { return part(7); }
const esp_partition_t *romPart() { return part(8); }

template <class T> void kvLoad(const char *key, T &v) {
  Preferences p;
  if (!p.begin("arcade", true)) return;
  if (p.getBytesLength(key) == sizeof v) p.getBytes(key, &v, sizeof v);
  p.end();
}
template <class T> bool kvStore(const char *key, const T &v) {
  Preferences p;
  if (!p.begin("arcade", false)) return false;
  bool ok = p.putBytes(key, &v, sizeof v) == sizeof v;
  p.end();
  return ok;
}

bool putSector(const esp_partition_t *p, uint32_t at, const uint8_t *buf) {
  return esp_partition_erase_range(p, at, SECTOR) == ESP_OK && esp_partition_write(p, at, buf, SECTOR) == ESP_OK;
}

// The power can go at any moment. A block goes to the spare sector first, so either the old or the new one is always whole.
bool saveSector(uint32_t at, const uint8_t *buf) {
  Redo r = {at, esp_rom_crc32_le(0, buf, SECTOR)};
  return putSector(part(6), SPARE, buf) && kvStore("redo", r) && putSector(savePart(), at, buf);
}

void saveRepair() {                              // at start: was the last block cut off half way?
  Redo r = {};
  kvLoad("redo", r);
  uint8_t *buf = r.crc ? (uint8_t *)malloc(SECTOR) : nullptr;
  if (!buf) return;
  auto holds = [&](const esp_partition_t *p, uint32_t at) { return esp_partition_read(p, at, buf, SECTOR) == ESP_OK && esp_rom_crc32_le(0, buf, SECTOR) == r.crc; };
  if (!holds(savePart(), r.at) && holds(part(6), SPARE)) Serial.printf("INFO save repaired: %d\n", putSector(savePart(), r.at, buf));
  free(buf);
}

void storageBegin() {
  kvLoad("rom", rom); kvLoad("saves", saves);
  rom.title[16] = 0;
  saveRepair();
}

int host_kv_get(const char *key, int dflt) {
  Preferences p;
  if (!p.begin("arcade", true)) return dflt;
  int v = p.getInt(key, dflt);
  p.end();
  return v;
}
void host_kv_set(const char *key, int v) {
  Preferences p;
  if (p.begin("arcade", false)) { p.putInt(key, v); p.end(); }
}

const uint8_t *host_rom(uint32_t *len) {
  if (len) *len = rom.len;
  if (!rom.len) return nullptr;
  if (!romMap && esp_partition_mmap(romPart(), 0, rom.len, ESP_PARTITION_MMAP_DATA, &romMap, &romHandle) != ESP_OK) romMap = nullptr;
  return (const uint8_t *)romMap;
}
void romUnmap() { if (romMap) esp_partition_munmap(romHandle); romMap = nullptr; }

int saveSlot() { for (int i = 0; i < 2; i++) if (rom.len && saves.crc[i] == rom.crc) return i; return -1; }

int host_save_read(uint8_t *to, uint32_t n) {
  int s = saveSlot();
  n = min(n, SAVE_SLOT);
  return s >= 0 && esp_partition_read(savePart(), s * SAVE_SLOT, to, n) == ESP_OK ? n : 0;
}

bool saveOk = true;
bool host_save_ok() { return saveOk; }

void host_save_write(const uint8_t *from, uint32_t n, uint32_t at) {
  saveOk = false;
  if (!rom.len || at >= SAVE_SLOT || n > SAVE_SLOT - at) return;
  uint8_t *buf = (uint8_t *)malloc(SECTOR);
  if (!buf) { Serial.println("INFO save skipped: no memory"); return; }
  int s = saveSlot();
  bool fresh = s < 0, ok = true;
  if (fresh) {                                   // take the free slot, else the one not used last
    s = !saves.crc[0] ? 0 : !saves.crc[1] ? 1 : 1 - saves.last;
    saves.crc[s] = 0;
    ok = kvStore("saves", saves);
    for (uint32_t a = 0; a < SAVE_SLOT && ok; a += SECTOR) { ok = esp_partition_erase_range(savePart(), s * SAVE_SLOT + a, SECTOR) == ESP_OK; delay(1); }
  }
  while (n && ok) {
    uint32_t base = s * SAVE_SLOT + at / SECTOR * SECTOR, off = at % SECTOR, k = min(n, SECTOR - off);
    ok = esp_partition_read(savePart(), base, buf, SECTOR) == ESP_OK;
    if (ok && (fresh || memcmp(buf + off, from, k))) { memcpy(buf + off, from, k); ok = saveSector(base, buf); }
    from += k; at += k; n -= k;
  }
  free(buf);
  if (ok && (fresh || saves.last != s)) { saves.crc[s] = rom.crc; saves.last = s; ok = kvStore("saves", saves); }
  if (!ok) Serial.println("INFO save failed");
  saveOk = ok;
}

// ---------- Upload ----------
struct Upload {                                  // where the bytes come from: the phone or the USB cable
  uint32_t len;
  const char *name;                              // from titleFromName
  int (*read)(uint8_t *to, int n);               // bytes read; 0 or less: the sender is gone
  void (*accepted)(uint32_t done);               // called after each piece is safely stored
};

bool readAll(const Upload &u, uint8_t *to, uint32_t n) {
  while (n) { int k = u.read(to, n); if (k <= 0) return false; to += k; n -= k; }
  return true;
}

void titleFromName(const char *name, char *title) {        // up to 16 letters, without .gb, .gbc or .nes; "" if no letter can be shown
  const char *dot = strrchr(name, '.');
  int len = dot && (!strcasecmp(dot, ".gb") || !strcasecmp(dot, ".gbc") || !strcasecmp(dot, ".nes")) ? dot - name : strlen(name), n = 0;
  for (int i = 0; i < len && n < 16; i++) {
    char c = name[i] >= 32 && name[i] < 127 && name[i] != '"' && name[i] != '\\' ? name[i] : ' ';
    if (n || c != ' ') title[n++] = c;
  }
  while (n && title[n - 1] == ' ') n--;
  title[n] = 0;
}

bool romReceive(const Upload &u, uint8_t *buf, char *err, int errLen) {
  auto no = [&](const char *why) { snprintf(err, errLen, "%s", why); return false; };
  uint32_t n = min(u.len, SECTOR), crc = 0;
  memset(buf, 0, SECTOR);
  if (!n) return no("The file is empty.");
  if (!readAll(u, buf, n)) return no("The file did not arrive. Try again.");
  Rom r = {u.len};
  bool nes = nesFile(buf, u.len);
  if (!(nes ? nesHeaderOk : gbHeaderOk)(buf, u.len, r.title, err, errLen)) return false;
  if ((nes || !strcmp(r.title, "Game")) && u.name[0]) snprintf(r.title, sizeof r.title, "%s", u.name);    // no title inside

  // From here the old game is gone.
  romUnmap();
  rom = {};
  if (!kvStore("rom", rom)) return no("The board could not save the game.");
  for (uint32_t at = 0; at < u.len; at += n) {
    n = min(u.len - at, SECTOR);
    if (at && !readAll(u, buf, n)) return no("Loading stopped. Send the game again.");
    crc = esp_rom_crc32_le(crc, buf, n);
    if (esp_partition_erase_range(romPart(), at, SECTOR) != ESP_OK || esp_partition_write(romPart(), at, buf, n) != ESP_OK)
      return no("The board could not save the game.");
    u.accepted(at + n);
    delay(1);
  }
  for (uint32_t at = 0; at < u.len; at += n) {             // read it back: does the flash hold what was sent?
    n = min(u.len - at, SECTOR);
    if (esp_partition_read(romPart(), at, buf, n) != ESP_OK) return no("The board could not save the game.");
    r.crc = esp_rom_crc32_le(r.crc, buf, n);
  }
  if (r.crc != crc) return no("The game was damaged. Send it again.");
  if (!kvStore("rom", r)) return no("The board could not save the game.");
  rom = r;
  return true;
}

bool romUpload(const Upload &u, char *err, int errLen) {
  uint8_t *buf = (uint8_t *)malloc(SECTOR);
  if (!buf) { snprintf(err, errLen, "The board is out of memory."); return false; }
  bool ok = romReceive(u, buf, err, errLen);
  free(buf);
  return ok;
}
