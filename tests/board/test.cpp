// Host tests for the board's own code: rom.h as it is, and the phone and key code cut out of phone.h and doom.ino by run.sh.
#include "../../doom/rom.h"

int stepsLeft = -1, fails = 0, checks = 0; bool nvsBroken = false;
std::map<std::string, std::string> nvs;
esp_partition_t flashParts[9];
bool lastStep() { return stepsLeft >= 0 && stepsLeft-- == 0; }
#define CHECK(x, ...) do { checks++; if (!(x)) { fails++; printf("FAIL line %d: %s  ", __LINE__, #x); printf("" __VA_ARGS__); puts(""); } } while (0)

// ---------- The phone ----------
uint32_t now = 0; bool messageDuringMillis = false;
extern volatile uint32_t phoneSeen;
uint32_t millis() { uint32_t t = now; if (messageDuringMillis) { now += 1; phoneSeen = now; } return t; }
#include "phone_cut.h"

void phone() {
  controller = 3; now = 10000; phoneSeen = 9990; CHECK(phoneReady());
  messageDuringMillis = true; CHECK(phoneReady(), "a message at the wrong moment looks like a lost phone"); messageDuringMillis = false;
  now = 20000; phoneSeen = 15001; CHECK(phoneReady()); phoneSeen = 15000; CHECK(!phoneReady());
  controller = NOBODY; phoneSeen = now; CHECK(!phoneReady());
}

// ---------- Doom's keys ----------
#define portENTER_CRITICAL(x)
#define portEXIT_CRITICAL(x)
#define pdMS_TO_TICKS(x) 0
#define LOW 0
struct Key { uint8_t key; bool down; };
std::string queued;
int keyQ, bootPin = 1; bool bootDown = false; uint16_t padPressed = 0;
const int G_MENU = 0, G_DOOM = 1, PIN_BOOT = 9; int game = G_DOOM;
void xQueueSend(int, Key *k, int) { queued += (k->down ? "+" : "-") + std::to_string(k->key); }
int digitalRead(int) { return bootPin; }
void gameWant(int) {}
#include "keys_cut.h"

void keys() {
  auto boot = [](bool down) { bootPin = !down; now += 50; bootButton(); };
  auto told = [] { std::string s = queued; queued = ""; return s; };
  now = 1000;
  keysSet(keysPhone, 0x10); CHECK(told() == "+5");
  boot(true); CHECK(told() == "+2");
  keysSet(keysPhone, 0x10); CHECK(told() == "", "the phone's heartbeat let go of the BOOT button");
  keysSet(keysPhone, 0x12); CHECK(told() == ""); boot(false); CHECK(told() == "", "BOOT let go of the phone's fire");
  keysSet(keysPhone, 0); std::string s = told(); CHECK(s == "-2-5", "%s", s.c_str());
  auto phone = [&](uint32_t bits) { keysSet(keysPhone, bits); return told(); };
  s = phone(9); CHECK(s == "+11", "Gun gave %s: it must not open doors or step", s.c_str());
  s = phone(0); CHECK(s == "-11", "%s", s.c_str());
  s = phone(8) + phone(1) + phone(5) + phone(0); CHECK(s == "+4+1-4+3-1-3", "%s", s.c_str());
}

// ---------- Names ----------
void names() {
  const char *all[][2] = {{"Dr. Robot", "Dr. Robot"}, {"Dr. Robot.gb", "Dr. Robot"}, {"Mr.Do", "Mr.Do"}, {"GAME.GBC", "GAME"}, {"No.1 Fun Game with a long name.gb", "No.1 Fun Game wi"},
    {"Star Quest.nes", "Star Quest"}, {"A.NES", "A"}, {".gb", ""}, {"", ""}, {"\xE3\x83\x9D\xE3\x82\xB1.gb", ""}, {"\xE3\x83\x9D 2", "2"}, {"a\"b\\c", "a b c"}};
  for (auto &a : all) { char t[17]; titleFromName(a[0], t); CHECK(!strcmp(t, a[1]), "%s gave \"%s\"", a[0], t); }
}

// ---------- Saves ----------
typedef std::vector<uint8_t> Bytes;
Bytes block(uint32_t seed) { Bytes b(SECTOR); for (auto &v : b) v = seed = seed * 73 + 41; return b; }
void boot() { stepsLeft = -1; rom = {}; saves = {}; storageBegin(); }
void insert(uint32_t crc) { rom = {32768, crc, "X"}; kvStore("rom", rom); }
void blank() { nvs.clear(); saves = {}; flashParts[6].b.assign(0x4D0000, 0xAA); flashParts[7].b.assign(65536, 0xFF); insert(1); }

void saving() {
  Bytes a = block(1), b = block(2), c = block(3), got(3 * SECTOR);
  int cuts = 0, kept = 0;
  for (int k = 0;; k++) {                            // cut the power in every step of writing b over a
    blank(); host_save_write(a.data(), SECTOR, 0); host_save_write(c.data(), SECTOR, SECTOR); CHECK(host_save_ok());
    stepsLeft = k;
    bool cut = false;
    try { host_save_write(b.data(), SECTOR, 0); } catch (PowerCut) { cut = true; }
    boot(); CHECK(host_save_read(got.data(), 2 * SECTOR) == 2 * SECTOR);
    bool isA = !memcmp(got.data(), a.data(), SECTOR), isB = !memcmp(got.data(), b.data(), SECTOR);
    CHECK(cut ? isA || isB : isB, "cut in step %d: the save is lost", k);
    CHECK(!memcmp(&got[SECTOR], c.data(), SECTOR));
    if (!cut) break;
    cuts++; kept += isA;
  }
  CHECK(cuts >= 2 && kept >= 1); printf("  power cut in %d places: the old save %d times, the new one %d times\n", cuts, kept, cuts - kept);
  CHECK(std::all_of(flashParts[6].b.begin(), flashParts[6].b.begin() + 4984789, [](uint8_t v) { return v == 0xAA; }), "the Doom data was touched");

  // Three games, two places. A cut while the third takes the first one's place must not bring old blocks back into it.
  for (int k = 0; k < 40; k++) {
    blank(); host_save_write(b.data(), SECTOR, 0); insert(2); host_save_write(b.data(), SECTOR, 0); insert(1); host_save_write(a.data(), SECTOR, SECTOR);
    insert(3); stepsLeft = k; Bytes none(SECTOR, 0xFF);
    bool cut = false; try { host_save_write(none.data(), SECTOR, 0); } catch (PowerCut) { cut = true; }
    boot(); int n = host_save_read(got.data(), 3 * SECTOR);
    CHECK(cut || n); if (n) CHECK(std::all_of(got.begin(), got.end(), [](uint8_t v) { return v == 0xFF; }), "step %d: another game's save", k);
    insert(1); CHECK(host_save_read(got.data(), 2 * SECTOR) && !memcmp(&got[SECTOR], a.data(), SECTOR), "step %d: the game played last lost its save", k);
  }
  blank(); host_save_write(a.data(), SECTOR, 0); CHECK(host_save_ok());
  nvsBroken = true; host_save_write(b.data(), SECTOR, 0); CHECK(!host_save_ok()); nvsBroken = false;
  boot(); host_save_read(got.data(), SECTOR); CHECK(!memcmp(got.data(), a.data(), SECTOR));
}

// ---------- Loading a game ----------
Bytes sent; size_t sentAt;
bool give(const Bytes &b, const char *file, char *err) {
  char name[17]; titleFromName(file, name); sent = b; sentAt = 0;
  return romUpload({(uint32_t)b.size(), name, [](uint8_t *to, int n) { n = std::min<int>(n, sent.size() - sentAt); memcpy(to, &sent[sentAt], n); sentAt += n; return n; }, [](uint32_t) {}}, err, 96);
}
void loadingNes() {
  blank(); for (auto &p : flashParts) if (p.b.empty()) p.b.assign(0x100000, 0xFF);
  Bytes game(16 + 32768 + 8192); for (size_t i = 0; i < game.size(); i++) game[i] = i * 7;
  memcpy(game.data(), "NES\x1a\2\1\0\0\0\0\0\0\0\0\0", 16);
  char err[96] = ""; stepsLeft = -1;
  CHECK(give(game, "My Game.nes", err), "%s", err); CHECK(!strcmp(rom.title, "My Game") && rom.len == game.size(), "%s", rom.title);
  boot(); CHECK(!strcmp(rom.title, "My Game") && rom.len == game.size(), "gone after a restart");
  Bytes bad = game; bad[6] = 0x50; uint32_t crc = rom.crc;
  CHECK(!give(bad, "Other.nes", err) && strstr(err, "cartridge type 5"), "%s", err); CHECK(rom.crc == crc && !strcmp(rom.title, "My Game"), "a refused file must leave the old game alone");
  CHECK(give(game, ".nes", err) && !strcmp(rom.title, "NES GAME"), "%s", rom.title);
}

int main() {
  phone(); keys(); names(); saving(); loadingNes();
  printf("%s: %d checks, %d failed\n", fails ? "FAILED" : "PASSED", checks, fails);
  return fails != 0;
}
