// Opens agnes (MIT, see agnes.c) so the tests can set and read what is inside.
#include "agnes.c"
#include "ref.h"
#include <string.h>

void *refOpen(const uint8_t *rom, uint32_t len) {
  agnes_t *a = agnes_make();
  if (agnes_load_ines_data(a, (void *)rom, len)) return a;
  agnes_destroy(a);
  return NULL;
}
void refClose(void *a) { agnes_destroy(a); }
int refFrame(void *a, uint8_t pad) {
  agnes_input_t in = {0};
  in.a = pad & 1; in.b = pad >> 1 & 1; in.select = pad >> 2 & 1; in.start = pad >> 3 & 1;
  in.up = pad >> 4 & 1; in.down = pad >> 5 & 1; in.left = pad >> 6 & 1; in.right = pad >> 7 & 1;
  agnes_set_input(a, &in, NULL);
  return agnes_next_frame(a);
}
const uint8_t *refScreen(void *a) { return ((agnes_t *)a)->ppu.screen_buffer; }
uint8_t *refRam(void *a) { return ((agnes_t *)a)->ram; }
int refStep(void *a, struct RefCpu *r) {
  cpu_t *c = &((agnes_t *)a)->cpu;
  c->pc = r->pc; c->sp = r->s; c->acc = r->a; c->x = r->x; c->y = r->y;
  cpu_restore_flags(c, r->p);
  c->interrupt = INTERRPUT_NONE; c->stall = 0;
  int cycles = cpu_tick(c);
  r->pc = c->pc; r->s = c->sp; r->a = c->acc; r->x = c->x; r->y = c->y; r->p = cpu_get_flags(c);
  return cycles;
}
