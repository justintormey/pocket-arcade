// The untouched Peanut-GB, to compare ours with.
#define ENABLE_SOUND 0
#define PEANUT_GB_HIGH_LCD_ACCURACY 1
#include "peanut_upstream.h"
#include "snap.h"
#include <setjmp.h>
#include <time.h>
static struct gb_s gb;
static const uint8_t *theRom;
static uint8_t ram[0x20000], fb[160 * 144];
static jmp_buf out;
static uint8_t romRead(struct gb_s *g, const uint_fast32_t a) { (void)g; return theRom[a]; }
static uint8_t ramRead(struct gb_s *g, const uint_fast32_t a) { (void)g; return ram[a & 0x7FFF]; }
static void ramWrite(struct gb_s *g, const uint_fast32_t a, const uint8_t v) { (void)g; ram[a & 0x7FFF] = v; }
static void error(struct gb_s *g, const enum gb_error_e e, const uint16_t a) { (void)g; (void)e; (void)a; longjmp(out, 1); }
static void line(struct gb_s *g, const uint8_t *px, const uint_fast8_t y) { (void)g; for (int i = 0; i < 160; i++) fb[y * 160 + i] = px[i] & 3; }
void refStart(const uint8_t *rom) {
  theRom = rom;
  memset(&gb, 0, sizeof gb); memset(ram, 0xFF, sizeof ram); memset(fb, 0, sizeof fb);
  gb_init(&gb, romRead, ramRead, ramWrite, error, NULL);
  gb_init_lcd(&gb, line);
}
int refFrame(uint8_t joypad, struct Snap *to) {
  gb.direct.joypad = joypad;
  if (setjmp(out)) return 0;
  gb_run_frame(&gb);
  TAKE_SNAP(to, gb); memcpy(to->fb, fb, sizeof fb);
  return 1;
}
double refTime(int frames) {
  clock_t t = clock();
  while (frames--) gb_run_frame(&gb);
  return (double)(clock() - t) / CLOCKS_PER_SEC;
}
