// The menu: Doom, Brickfall, Sleigh Run, and the game sent from the phone.
#include <Adafruit_GFX.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include "menu.h"

namespace {
enum { BACK, ROW, PICK, INK, SOFT, GOLD, WARN };
const uint16_t pal[256] = {0x1026, 0x210B, 0xE8A3, 0xFFFF, 0xB5D9, 0xFE8C, 0x9004};
const int W = 320, H = 172, ROWS = 4;
GFXcanvas8 *c;
int sel;
uint32_t shown;

int width(const char *s, const GFXfont *f) {
  int16_t x, y; uint16_t w, h;
  c->setFont(f); c->getTextBounds(s, 0, 0, &x, &y, &w, &h);
  return w;
}

void text(const char *s, int x, int y, uint8_t color, const GFXfont *f) {
  c->setFont(f); c->setTextColor(color); c->setCursor(x, y); c->print(s);
}

void centered(const char *s, int y, uint8_t color, const GFXfont *f) { text(s, (W - width(s, f)) / 2, y, color, f); }

void wrapped(const char *s, int y, int maxW) {            // breaks at spaces
  char line[80] = "";
  while (*s) {
    int n = strcspn(s, " ");
    char longer[80];
    snprintf(longer, sizeof longer, "%s%s%.*s", line, *line ? " " : "", n, s);
    if (*line && width(longer, &FreeSansBold12pt7b) > maxW) { centered(line, y, INK, &FreeSansBold12pt7b); y += 28; snprintf(line, sizeof line, "%.*s", n, s); }
    else strcpy(line, longer);
    s += n; while (*s == ' ') s++;
  }
  centered(line, y, INK, &FreeSansBold12pt7b);
}

void draw() {
  c->fillScreen(BACK);
  if (*menuErr()) {
    c->fillRoundRect(8, 8, W - 16, H - 16, 12, WARN);
    wrapped(menuErr(), 46, W - 48);
    centered("Press A", H - 22, GOLD, &FreeSansBold9pt7b);
    return;
  }
  centered("Pocket Arcade", 28, GOLD, &FreeSansBold18pt7b);
  const char *rows[] = {"Doom", "Brickfall", "Sleigh Run", *menuRom() ? menuRom() : "Load a game from the phone"};
  for (int i = 0; i < ROWS; i++) {
    int y = 36 + i * 29;
    const GFXfont *f = width(rows[i], &FreeSansBold12pt7b) < 264 ? &FreeSansBold12pt7b : &FreeSansBold9pt7b;
    c->fillRoundRect(10, y, W - 20, 26, 8, i == sel ? PICK : ROW);
    if (i == sel) c->fillTriangle(20, y + 5, 20, y + 21, 31, y + 13, INK);
    text(rows[i], 42, y + (f == &FreeSansBold12pt7b ? 21 : 19), i == ROWS - 1 && !*menuRom() ? SOFT : INK, f);
  }
  char s[48];
  snprintf(s, sizeof s, "Wi-Fi: %s", AP_NAME);
  centered(phoneReady() ? "Phone connected" : s, 164, SOFT, &FreeSansBold9pt7b);
}

uint32_t looks() {                                        // changes when the picture must
  uint32_t h = sel * 2 + phoneReady() + 7;
  for (const char *s : {menuRom(), menuErr()}) { for (; *s; s++) h = h * 31 + *s; h = h * 31 + 1; }
  return h;
}

bool start(uint32_t, char *err, int errLen) {
  c = new GFXcanvas8(W, H);
  if (!c || !c->getBuffer()) { snprintf(err, errLen, "The board is out of memory."); delete c; c = nullptr; return false; }
  c->setTextWrap(false);
  shown = 0;
  return true;
}

bool frame(const Pad &pad, uint32_t, Frame *out) {
  if (*menuErr()) { if (pad.pressed) menuErrSeen(); }
  else {
    if (pad.pressed & PAD_UP) sel = (sel + ROWS - 1) % ROWS;
    if (pad.pressed & (PAD_DOWN | PAD_SELECT)) sel = (sel + 1) % ROWS;
    if (pad.pressed & (PAD_A | PAD_START)) gameWant(G_DOOM + sel);
  }
  *out = {c->getBuffer(), W, H, W, pal};
  if (looks() == shown) return false;
  shown = looks();
  draw();
  return true;
}

void state(GameState *s) { *s = {"menu", 0, 0, 1, 0}; }
void nothing() {}
void stop() { delete c; c = nullptr; }
}

void menuProgress(const char *what, int percent, Frame *out) {
  shown = 0;
  c->fillScreen(BACK);
  centered("Loading", 48, GOLD, &FreeSansBold18pt7b);
  centered(what, 82, INK, &FreeSansBold12pt7b);
  c->drawRoundRect(30, 104, W - 60, 30, 8, SOFT);
  c->fillRoundRect(34, 108, max(8, (W - 68) * percent / 100), 22, 5, PICK);
  *out = {c->getBuffer(), W, H, W, pal};
}

const GameApi menuApi = {"menu", start, frame, nothing, state, stop};
