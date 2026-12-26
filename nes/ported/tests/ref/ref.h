#pragma once
#include <stdint.h>
struct RefCpu { uint16_t pc; uint8_t a, x, y, s, p; };
#ifdef __cplusplus
extern "C" {
#endif
void *refOpen(const uint8_t *rom, uint32_t len);
void refClose(void *a);
int refFrame(void *a, uint8_t pad);
const uint8_t *refScreen(void *a);          // 256 x 240, colours 0 to 63
uint8_t *refRam(void *a);
int refStep(void *a, struct RefCpu *r);     // one instruction; gives its cycles
#ifdef __cplusplus
}
#endif
