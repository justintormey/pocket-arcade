// Pocket Arcade on the Waveshare ESP32-C6-LCD-1.47, with a phone as the gamepad.
// This file is the screen, the buttons, the serial port and changing games. phone.h is Wi-Fi, rom.h is storage,
// menu.cpp the menu. src/engine is the GPL ESP32-C3 Doom port by Sprite_tm (from doomhack's GBADoom, from PrBoom,
// from id Software's Doom).
#include <hal/usb_serial_jtag_ll.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <Preferences.h>
#include <SPI.h>
#include <atomic>
#include <driver/spi_master.h>
#include <esp_partition.h>
#include "src/board.h"
#include "src/game.h"
#include "src/gb/gb.h"
#include "src/nes/nes.h"
#include "menu.h"
#include "rom.h"

#define VERSION_STR "0.2.4"
const int PIN_MOSI = 6, PIN_SCLK = 7, PIN_CS = 14, PIN_DC = 15, PIN_RST = 21, PIN_BL = 22, PIN_LED = 8, PIN_BOOT = 9;
const int SCR_W = 320, SCR_H = 172, FB_W = 240, FB_H = 160;
const int ROWS = 8, BUFS = 3;          // the picture goes out in strips of ROWS lines
const unsigned WAD_BYTES = 4984789;
const char *const GAME_NAMES[] = {"menu", "doom", "bricks", "sleigh", "gb"};
const GameApi *GAMES[] = {&menuApi, nullptr, &bricksApi, &sleighApi, &gbApi};    // Doom is not a loop, it has its own task. gb: the loaded game, NES too

Adafruit_ST7789 tft(&SPI, PIN_CS, PIN_DC, PIN_RST);
spi_device_handle_t lcd;
spi_transaction_t strip[BUFS];
uint16_t *stripBuf[BUFS];
int inFlight = 0, nextStrip = 0;
uint16_t pal[256], xMap[SCR_W];        // pal is in the screen's byte order
volatile uint32_t frames = 0, lcdUs = 0;
volatile uint32_t pressAt = 0;         // for info(): when a button went down, until the picture after it is out
uint32_t pressMs = 0, workUs = 0, workMax = 0;       // that delay; a game's time for one picture, average and longest
volatile bool shotWanted = false;
SemaphoreHandle_t serialMux;           // one message at a time: pictures, logs and answers share the port

struct SerialLock {
  SerialLock() { xSemaphoreTakeRecursive(serialMux, portMAX_DELAY); }
  ~SerialLock() { xSemaphoreGiveRecursive(serialMux); }
};

#include "phone.h"

// ---------- What the phone sees ----------
struct Status { int game; GameState s; char rom[17], err[96]; };
Status status = {G_MENU, {"menu", 0, 0, 1, 0}};       // only the main loop writes it
portMUX_TYPE statusMux = portMUX_INITIALIZER_UNLOCKED;
char problem[96];                                     // plain words for the player, "" if all is well
volatile bool loading = false;

void stateJson(char *to, int len, const char *err) {
  Status c;
  portENTER_CRITICAL(&statusMux); c = status; portEXIT_CRITICAL(&statusMux);
  snprintf(to, len, "{\"v\":\"" VERSION_STR "\",\"game\":\"%s\",\"state\":\"%s\",\"score\":%d,\"best\":%d,\"level\":%d,\"lines\":%d,"
           "\"rom\":\"%s\",\"romMax\":%lu,\"err\":\"%s\"}", GAME_NAMES[c.game], c.s.state, c.s.score, c.s.best, c.s.level, c.s.lines,
           c.rom, GB_ROM_MAX, err ? err : c.err);
}

// ---------- Keys ----------
struct Key { uint8_t key; bool down; };
QueueHandle_t keyQ;                                   // Doom's
portMUX_TYPE keyMux = portMUX_INITIALIZER_UNLOCKED;
uint32_t keysPhone = 0, keysBoot = 0, keysNow = 0;    // who holds what, and what Doom was told
uint16_t padPhone = 0, padPressed = 0;
bool bootDown = false;
volatile bool tiltOn = false, pauseWanted = false;
volatile int8_t tiltNow = 0;
std::atomic<int> wanted{-1};                          // the game somebody asked for
volatile int game = G_MENU;

void keysSet(uint32_t &who, uint32_t held) {          // bit n is Doom key n+1; only changes are queued
  Key ch[11]; int n = 0;
  held &= 0x3FF;
  if ((held & 9) == 9) held ^= 9 | 0x400;             // 9 is Gun, not Open and Step right: Doom key 11
  portENTER_CRITICAL(&keyMux);
  who = held;
  uint32_t mask = keysPhone | keysBoot;
  for (int i = 0; i < 11; i++) if ((mask ^ keysNow) >> i & 1) ch[n++] = {(uint8_t)(i + 1), (bool)(mask >> i & 1)};
  keysNow = mask;
  portEXIT_CRITICAL(&keyMux);
  for (int i = 0; i < n; i++) xQueueSend(keyQ, &ch[i], pdMS_TO_TICKS(50));
}

bool board_next_key(int *key, bool *down) {
  static uint32_t pressedAt[16];
  Key k;
  if (xQueuePeek(keyQ, &k, 0) != pdTRUE) return false;
  if (!k.down && millis() - pressedAt[k.key] < 90) return false;   // a quick tap must last a few game ticks
  xQueueReceive(keyQ, &k, 0);
  if (k.down) pressedAt[k.key] = millis();
  *key = k.key; *down = k.down;
  return true;
}

void padSet(uint16_t held) {
  portENTER_CRITICAL(&keyMux);
  if (held & ~padPhone) pressAt = millis();
  padPressed |= held & ~padPhone;
  padPhone = held;
  portEXIT_CRITICAL(&keyMux);
}

Pad padTake() {
  portENTER_CRITICAL(&keyMux);
  Pad p = {(uint16_t)(padPhone | (bootDown ? PAD_A : 0)), padPressed, tiltOn, tiltNow};
  padPressed = 0;
  portEXIT_CRITICAL(&keyMux);
  return p;
}

void releaseAll() { padSet(0); tiltOn = false; tiltNow = 0; if (game == G_DOOM) keysSet(keysPhone, 0); }

bool command(const char *s) {          // from the phone or the USB cable; the main loop does the slow part
  switch (*s) {
    case 'b': padSet(strtoul(s + 1, nullptr, 16)); break;
    case 'm': if (game == G_DOOM) keysSet(keysPhone, strtoul(s + 1, nullptr, 16)); break;
    case 't': tiltOn = s[1] != 'x'; tiltNow = tiltOn ? constrain(atoi(s + 1), -100, 100) : 0; return false;
    case 'p': pauseWanted = true; break;
    case 'g': for (int i = 0; i < G_COUNT; i++) if (!strcmp(s + 1, GAME_NAMES[i])) gameWant(i);
  }
  return true;
}

// ---------- Screen ----------
void lcdDrain(int keep) {
  spi_transaction_t *done;
  while (inFlight > keep) { spi_device_get_trans_result(lcd, &done, portMAX_DELAY); inFlight--; }
}

void lcdCmd(uint8_t cmd, const uint8_t *data = nullptr, int len = 0) {
  lcdDrain(0);
  spi_transaction_t t = {};
  digitalWrite(PIN_DC, LOW);
  t.length = 8; t.tx_buffer = &cmd;
  spi_device_polling_transmit(lcd, &t);
  digitalWrite(PIN_DC, HIGH);
  if (!len) return;
  t = {}; t.length = len * 8; t.tx_buffer = data;
  spi_device_polling_transmit(lcd, &t);
}

void lcdFast() {                       // hand the bus from Adafruit's driver to DMA
  SPI.end();
  spi_bus_config_t bus = {};
  bus.mosi_io_num = PIN_MOSI; bus.miso_io_num = -1; bus.sclk_io_num = PIN_SCLK;
  bus.quadwp_io_num = -1; bus.quadhd_io_num = -1; bus.max_transfer_sz = SCR_W * ROWS * 2;
  ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
  spi_device_interface_config_t dev = {};
  dev.clock_speed_hz = 80000000; dev.spics_io_num = PIN_CS; dev.queue_size = BUFS;
  ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &dev, &lcd));
  for (auto &b : stripBuf) { b = (uint16_t *)heap_caps_malloc(SCR_W * ROWS * 2, MALLOC_CAP_DMA); assert(b); }
  const uint8_t mad = 0xA0, rows[] = {0, 34, 0, 34 + SCR_H - 1};
  lcdCmd(0x36, &mad, 1); lcdCmd(0x2B, rows, 4);
}

void IRAM_ATTR lcdSend(const uint8_t *px, int w, int h, int outW) {
  lcdCmd(0x2C);
  for (int y = 0; y < SCR_H; y += ROWS) {
    int n = min(ROWS, SCR_H - y);
    lcdDrain(BUFS - 1);
    uint16_t *d = stripBuf[nextStrip];
    for (int r = 0; r < n; r++) {
      if (!px) { memset(d, 0, outW * 2); d += outW; continue; }        // no picture: black
      const uint8_t *s = px + (y + r) * h / SCR_H * w;
      for (int x = 0; x < outW; x++) *d++ = pal[s[xMap[x]]];
    }
    spi_transaction_t &t = strip[nextStrip];
    t = {}; t.length = outW * n * 16; t.tx_buffer = stripBuf[nextStrip];
    ESP_ERROR_CHECK(spi_device_queue_trans(lcd, &t, portMAX_DELAY));
    inFlight++; nextStrip = (nextStrip + 1) % BUFS;
  }
}

void lcdColumns(int outW) {
  const int x0 = (SCR_W - outW) / 2, x1 = x0 + outW - 1;
  const uint8_t cols[] = {(uint8_t)(x0 >> 8), (uint8_t)x0, (uint8_t)(x1 >> 8), (uint8_t)x1};
  lcdCmd(0x2A, cols, 4);
}

void shotSend(const uint8_t *px, int w, int h, int outW) {             // picture for tools/board.py
  shotWanted = false;
  SerialLock l;
  Serial.printf("SHOT %d %d %d\n", w, h, outW);
  uint16_t p[64];
  for (int i = 0; i < 256; i += 64) { for (int k = 0; k < 64; k++) p[k] = __builtin_bswap16(pal[i + k]); Serial.write((uint8_t *)p, sizeof p); }
  Serial.write(px, w * h); Serial.flush();
}

void lcdDraw(const uint8_t *px, int w, int h, int outW) {
  static int wasW = 0, wasOut = 0;
  uint32_t t0 = micros();
  if (w != wasW || outW != wasOut) {
    if (outW < wasOut || !wasOut) { lcdColumns(SCR_W); lcdSend(nullptr, 0, 0, SCR_W); }    // clear the sides
    for (int x = 0; x < outW; x++) xMap[x] = x * w / outW;
    lcdColumns(outW);
    wasW = w; wasOut = outW;
  }
  lcdSend(px, w, h, outW);
  lcdUs = micros() - t0;
  frames = frames + 1;
}

void frameDraw(const Frame &f) {
  for (int i = 0; i < 256; i++) pal[i] = __builtin_bswap16(f.pal[i]);
  lcdDraw(f.px, f.w, f.h, f.outW);
}

void lcd_set_pal(const uint8_t *p) {
  for (int i = 0; i < 256; i++, p += 3) pal[i] = __builtin_bswap16((p[0] & 0xF8) << 8 | (p[1] & 0xFC) << 3 | p[2] >> 3);
}

void lcd_render_fb(const uint8_t *fb) {
  lcdDraw(fb, FB_W, FB_H, SCR_W);
  if (shotWanted) shotSend(fb, FB_W, FB_H, SCR_W);
}

// ---------- Small services for the engine ----------
void board_log(const char *m) { SerialLock l; Serial.printf("DOOM %s\n", m); }

void board_fatal(const char *m) {
  for (int i = 0; i < 5; i++) { Serial.printf("FATAL %s (free %u, biggest %u)\n", m, ESP.getFreeHeap(), ESP.getMaxAllocHeap()); delay(2000); }
  ESP.restart();
}

void board_glow(uint8_t r, uint8_t g, uint8_t b) {
  static uint32_t last = 0xFFFFFFFF;
  uint32_t v = r << 16 | g << 8 | b;
  if (v == last) return;
  last = v;
  rgbLedWriteOrdered(PIN_LED, LED_COLOR_ORDER_RGB, r, g, b);
}

uint8_t saved[1024];
void board_load(uint8_t *to, unsigned n, unsigned at) { if (at + n <= sizeof saved) memcpy(to, saved + at, n); }
void board_save(const uint8_t *from, unsigned n, unsigned at) {
  if (at + n > sizeof saved || !memcmp(saved + at, from, n)) return;
  memcpy(saved + at, from, n);
  Preferences p;
  if (p.begin("doom", false)) { p.putBytes("save", saved, sizeof saved); p.end(); }
}

// ---------- Doom ----------
RTC_NOINIT_ATTR uint32_t bootInto;     // survives a restart: go straight into Doom
const uint32_t INTO_DOOM = 0xD0035EED;
TaskHandle_t doomTask = nullptr;
bool doomUsed = false;                 // its globals are only good once
volatile bool doomStop = false, doomEnded = true, doomPause = false, doomMenu = false;

void board_quit() { gameWant(G_MENU); }
bool board_stop_wanted() { return doomStop; }
bool board_pause_wanted(bool menuUp) { doomMenu = menuUp; bool p = doomPause; doomPause = false; return p; }

void doomRun(void *) {
  const void *wad; esp_partition_mmap_handle_t h;
  esp_err_t e = esp_partition_mmap(part(6), 0, WAD_BYTES, ESP_PARTITION_MMAP_DATA, &wad, &h);
  if (e != ESP_OK) board_fatal(esp_err_to_name(e));
  doom_main((const unsigned char *)wad, WAD_BYTES);
  lcdDrain(0);
  esp_partition_munmap(h);
  doomEnded = true;
  vTaskDelete(nullptr);
}

bool doomStart(char *err, int errLen) {
  char id[4] = {};
  if (part(6)) esp_partition_read(part(6), 0, id, 4);
  if (memcmp(id, "IWAD", 4)) { snprintf(err, errLen, "Doom is not on this board yet."); return false; }
  if (doomUsed) { bootInto = INTO_DOOM; ESP.restart(); }
  doomUsed = true; doomStop = doomEnded = doomPause = doomMenu = false;
  xQueueReset(keyQ); keysPhone = keysBoot = keysNow = 0;
  if (xTaskCreate(doomRun, "doom", 12288, nullptr, 1, &doomTask) == pdPASS) return true;
  doomEnded = true;
  snprintf(err, errLen, "The board is out of memory.");
  return false;
}

void doomLeave() {
  doomStop = true;
  for (uint32_t t = millis(); !doomEnded; delay(5)) if (millis() - t > 6000) ESP.restart();   // stuck: the menu comes back by itself
  delay(30);                           // the idle task gives its stack back
  doomTask = nullptr;
  board_glow(0, 0, 0);
}

// ---------- Changing games ----------
uint32_t startedAt;
Frame lastFrame;                       // for pictures over USB when the game is not drawing

const char *menuRom() { return rom.title; }
const char *menuErr() { return problem; }
void menuErrSeen() { problem[0] = 0; }
void gameWant(int g) { if (!loading) wanted = g; }

bool gameStart(int g) {
  lastFrame = {};
  startedAt = millis();
  if (g == G_GB) {
    uint32_t len = 0;
    const uint8_t *file = host_rom(&len);
    GAMES[G_GB] = nesFile(file, len) ? &nesApi : &gbApi;
  }
  if (!(g == G_DOOM ? doomStart(problem, sizeof problem) : GAMES[g]->start(esp_random(), problem, sizeof problem))) return false;
  padTake();                           // the press that picked the game is not for the game
  pauseWanted = false;
  game = g;
  return true;
}

void gameSwitch(int g) {
  if (g == game) return;
  problem[0] = 0;
  if (g == G_GB && !rom.len) { snprintf(problem, sizeof problem, "Send a game from the phone first."); return; }
  if (game == G_DOOM) doomLeave(); else GAMES[game]->stop();
  romUnmap();
  if (!gameStart(g) && !gameStart(G_MENU)) board_fatal("no memory for the menu");
  SerialLock l;
  Serial.printf("INFO game=%s free=%u biggest=%u\n", GAME_NAMES[game], ESP.getFreeHeap(), ESP.getMaxAllocHeap());
}

void gameLoop() {
  if (game == G_DOOM) {
    if (pauseWanted) { pauseWanted = false; doomPause = true; }
    return;
  }
  if (pauseWanted) { pauseWanted = false; GAMES[game]->pause(); }
  Frame f = lastFrame;
  uint32_t t0 = micros(), asked = pressAt;
  if (GAMES[game]->frame(padTake(), millis() - startedAt, &f)) {
    uint32_t us = micros() - t0;
    workUs = (workUs * 15 + us) / 16; workMax = max(workMax, us);
    lastFrame = f; frameDraw(f);
    if (asked) { pressMs = millis() - asked; pressAt = 0; }
  }
  if (shotWanted && lastFrame.px) shotSend(lastFrame.px, lastFrame.w, lastFrame.h, lastFrame.outW);
}

void statusUpdate() {                  // tells the phone when something changed, at most 10 times a second
  static uint32_t sentAt = 0;
  static bool dirty = false;
  Status n = {};
  n.game = game;
  if (loading) n.s = {"load", 0, 0, 1, 0};
  else if (game == G_DOOM) n.s = {doomMenu ? "pause" : "play", 0, 0, 1, 0};
  else GAMES[game]->state(&n.s);
  strcpy(n.rom, rom.title); strcpy(n.err, problem);
  if (memcmp(&n, &status, sizeof n)) {
    portENTER_CRITICAL(&statusMux); status = n; portEXIT_CRITICAL(&statusMux);
    dirty = true;
  }
  if (dirty && millis() - sentAt >= 100) { dirty = false; sentAt = millis(); phonePush(); }
}

// ---------- Loading a game ----------
uint32_t upLen;
char upName[64];

void upProgress(uint32_t done) {
  static int shown = -1;
  int percent = (uint64_t)done * 100 / upLen;
  if (percent / 4 == shown / 4 && done > SECTOR && percent < 100) return;
  shown = percent;
  Frame f;
  menuProgress(upName[0] ? upName : "your game", percent, &f);
  lastFrame = f; frameDraw(f);
  if (shotWanted && percent >= 50) shotSend(f.px, f.w, f.h, f.outW);     // "s" just before "U": a picture half way
  statusUpdate();
}

int readPhone(uint8_t *to, int n) {
  for (int tries = 0; tries < 3; tries++) {           // 2 s each
    int k = httpd_req_recv(romReq, (char *)to, n);
    if (k != HTTPD_SOCK_ERR_TIMEOUT) return k;
  }
  return 0;
}

int readUsb(uint8_t *to, int n) {
  for (uint32_t t = millis(); millis() - t < 5000; delay(1)) if (Serial.available()) return Serial.read(to, n);
  return 0;
}
void usbAccepted(uint32_t done) { if (done % SECTOR == 0) { SerialLock l; Serial.print("+"); } upProgress(done); }

bool upload(uint32_t len, int (*read)(uint8_t *, int), void (*accepted)(uint32_t), char *err, int errLen) {
  if (game != G_MENU) { snprintf(err, errLen, "Go back to the games list first."); return false; }
  upLen = len;
  loading = true; problem[0] = 0;
  statusUpdate();
  bool ok = romUpload({len, upName, read, accepted}, err, errLen);
  if (!ok) snprintf(problem, sizeof problem, "%s", err);
  wanted = -1;                                        // taps made while loading do not count
  loading = false;
  statusUpdate();
  return ok;
}

void uploadFromPhone() {
  httpd_req_t *r = romReq;
  char q[CONFIG_HTTPD_MAX_URI_LEN + 1], v[sizeof q] = "", err[96];   // a value that does not fit is not copied at all
  if (httpd_req_get_url_query_str(r, q, sizeof q) == ESP_OK) httpd_query_key_value(q, "name", v, sizeof v);
  unescape(v);
  titleFromName(v, upName);
  bool ok = upload(r->content_len, readPhone, upProgress, err, sizeof err);
  romReply(r, ok ? "200 OK" : game == G_MENU ? "400 Bad Request" : "409 Conflict", ok ? rom.title : err);
  if (!ok) romDrain(r);
  httpd_handle_t hd = r->handle; int fd = httpd_req_to_sockfd(r);
  httpd_req_async_handler_complete(r);
  httpd_sess_trigger_close(hd, fd);
  romReq = nullptr;
}

void uploadFromUsb(const char *s) {                   // "<size> <name>"
  char err[96], json[160], *name;
  uint32_t len = strtoul(s, &name, 10);
  titleFromName(*name ? name + 1 : name, upName);
  bool ok = upload(len, readUsb, usbAccepted, err, sizeof err);
  if (!ok) for (uint32_t t = millis(); millis() - t < 300; delay(1)) while (Serial.available()) { Serial.read(); t = millis(); }
  uploadJson(json, sizeof json, ok, ok ? rom.title : err);
  SerialLock l;
  Serial.printf("<%s\n", json);
}

// ---------- Serial port, for tests ----------
#include "selftest.h"

void info() {
  static uint32_t lastFrames = 0, lastAt = 0;
  uint32_t f = frames, t = millis();
  GbSpeed gb = gbSpeed(); NesSpeed nes = nesSpeed();
  SerialLock l;
  Serial.printf("INFO v%s game=%s fps=%.1f lcd=%.1fms work=%.1f/%.1fms press=%lums gb=%d/%d nes=%d/%d free=%u min=%u biggest=%u doomStack=%u loopStack=%u phone=%d joined=%d web=%s reset=%d up=%lus joins=%lu leaves=%lu why=%lu ip=%s web_opens=%lu ws_opens=%lu\n",
                VERSION_STR, GAME_NAMES[game], (f - lastFrames) * 1000.0 / max(1UL, t - lastAt), lcdUs / 1000.0,
                workUs / 1000.0, workMax / 1000.0, pressMs, gb.game, gb.drawn, nes.game, nes.drawn, ESP.getFreeHeap(),
                ESP.getMinFreeHeap(), ESP.getMaxAllocHeap(), doomTask ? uxTaskGetStackHighWaterMark(doomTask) : 0,
                uxTaskGetStackHighWaterMark(nullptr), phoneReady(), WiFi.softAPgetStationNum(), esp_err_to_name(webErr), esp_reset_reason(), t / 1000,
                joins, leaves, leaveWhy, IPAddress(phoneIp).toString().c_str(), webOpens, wsOpens);
  lastFrames = f; lastAt = t; workMax = 0;
}

void serialLine(const char *s) {
  if (*s == 'U') return uploadFromUsb(s + 1);
  controller = BY_USB; phoneSeen = millis();
  if (!command(s + 1)) return;
  char json[JSON_MAX];
  stateJson(json, sizeof json, nullptr);
  SerialLock l;
  Serial.printf("<%s\n", json);
}

void serialPoll() {                    // s, i, l, L act at once; ">message" and "U<size> <name>" are lines
  static char line[96]; static int n = 0;
  static uint32_t at = 0;
  if (n && millis() - at > 300) n = 0;  // the rest of this line got lost: do not wait for it
  while (Serial.available()) {
    char c = Serial.read();
    at = millis();
    if (n) {
      if (c == '\n') { line[n] = 0; n = 0; serialLine(line); }
      else if (c != '\r' && n < (int)sizeof line - 1) line[n++] = c;
    } else if (c == '>' || c == 'U') line[n++] = c;
    else if (c == 's') shotWanted = true;
    else if (c == 'i') info();
    else if (c == 'L') xTaskCreate(phoneSelfTestRom, "selftest", 8192, nullptr, 1, nullptr);
    else if (c == 'l') xTaskCreate(phoneSelfTest, "selftest", 6144, nullptr, 1, nullptr);
  }
}

// ---------- Start-up ----------
void setup() {
  serialMux = xSemaphoreCreateRecursiveMutex();
  Serial.setTxBufferSize(2048); Serial.setRxBufferSize(SECTOR + 256); Serial.begin(115200); Serial.setTxTimeoutMs(100);
  uint8_t junk[64];                    // bytes that came in while starting would block the port for good
  while (usb_serial_jtag_ll_rxfifo_data_available()) usb_serial_jtag_ll_read_rxfifo(junk, sizeof junk);
  pinMode(PIN_BOOT, INPUT_PULLUP); pinMode(PIN_BL, OUTPUT); digitalWrite(PIN_BL, LOW);
  keyQ = xQueueCreate(64, sizeof(Key));
  Preferences p;
  if (p.begin("doom", true)) { p.getBytes("save", saved, sizeof saved); p.end(); }
  storageBegin();
  board_glow(0, 0, 0);
  SPI.begin(PIN_SCLK, -1, PIN_MOSI, -1);
  tft.init(172, 320); tft.setRotation(1); tft.fillScreen(ST77XX_BLACK);
  lcdFast();
  phoneBegin();
  bool doom = esp_reset_reason() == ESP_RST_SW && bootInto == INTO_DOOM;
  bootInto = 0;
  if (!(doom && gameStart(G_DOOM)) && !gameStart(G_MENU)) board_fatal("no memory for the menu");
  digitalWrite(PIN_BL, HIGH);
  Serial.printf("INFO start game=%s rom=%s free=%u biggest=%u\n", GAME_NAMES[game], rom.title, ESP.getFreeHeap(), ESP.getMaxAllocHeap());
}

void bootButton() {                    // short press: A, or fire in Doom. Held 4 s: the menu
  static uint32_t at = 0;
  static bool done = false;
  bool down = digitalRead(PIN_BOOT) == LOW;
  if (down != bootDown && millis() - at > 20) {       // 20 ms: let the contacts settle
    at = millis(); done = false;
    portENTER_CRITICAL(&keyMux);
    bootDown = down;
    if (down) padPressed |= PAD_A;
    portEXIT_CRITICAL(&keyMux);
    if (game == G_DOOM) keysSet(keysBoot, down ? 2 : 0);
  }
  if (down && !done && millis() - at > 4000) { done = true; gameWant(G_MENU); }
}

void phoneWatch() {                    // phone gone or changed: let go of everything it held
  static bool was = false;
  static int who = NOBODY;
  bool ready = phoneReady();
  if (was && !ready) { releaseAll(); pauseWanted = true; }
  else if (ready && who != controller) releaseAll();
  was = ready; who = controller;
}

void loop() {
  serialPoll();
  bootButton();
  phoneWatch();
  int g = wanted.exchange(-1);
  if (g >= 0) gameSwitch(g);
  if (romReq) uploadFromPhone();
  gameLoop();
  statusUpdate();
  delay(game == G_DOOM ? 5 : 1);
}
