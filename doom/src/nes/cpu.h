// The 6502. Registers live in local variables, each instruction jumps straight to the next, time is counted in dots (3 to a cycle).
#pragma once
#include "machine.h"

uint8_t ioRead(Nes *n, uint32_t at);                 // 0x2000-0x5FFF
void ioWrite(Nes *n, uint32_t at, uint8_t v);        // all but RAM. Sets n->event if the CPU loop has something to do

static NES_INLINE uint8_t memRead(Nes *n, uint32_t at) {
  if (at < 0x2000) return n->ram[at & 0x7FF];
  if (at >= 0x6000) return *(const uint8_t *)(n->bank[at >> 13] + at);
  return ioRead(n, at);
}
static NES_INLINE void memWrite(Nes *n, uint32_t at, uint8_t v) {
  if (at < 0x2000) n->ram[at & 0x7FF] = v;
  else ioWrite(n, at, v);
}

// Finds the code at an address. The last 2 bytes of each block go through patch[], so no instruction reads past its block.
static NES_HOT const uint8_t *codeAt(Nes *n, uint32_t at) {
  at &= 0xFFFF;
  uint32_t size = at < 0x2000 ? 0x800 : 0x2000, first = at & ~(size - 1);
  uintptr_t mem = at < 0x2000 ? (uintptr_t)n->ram - first : n->bank[at >> 13];
  if (mem && at < first + size - 2) {
    n->base = mem;
    n->codeStart = (const uint8_t *)(mem + first);
    n->codeEnd = n->codeStart + size - 2;
    return (const uint8_t *)(mem + at);
  }
  for (uint32_t i = 0; i < 3; i++) {
    uint32_t a = (at + i) & 0xFFFF;
    n->patch[i] = a >= 0x2000 && a < 0x6000 ? a >> 8 : memRead(n, a);
  }
  n->base = (uintptr_t)n->patch - at;
  n->codeStart = n->codeEnd = n->patch + 1;          // good for one instruction
  return n->patch;
}

// Waiting loops: "load or BIT, maybe one compare or AND, branch back". Nothing in them changes until the next event, so
// whole rounds are skipped. Called after a round is known to have run. Gives back the time left; the same as running it would.
static NES_HOT int32_t idleSkip(Nes *n, const uint8_t *c, int len, int32_t left, int32_t took) {
  bool zp = !(c[0] & 8);
  uint32_t at = zp ? c[1] : c[1] | c[2] << 8;
  int k = zp ? 2 : 3, cost = (zp ? 3 : 4) * 3 + 9;
  if (k + 2 != len) {
    if (c[k] == 0x29 || c[k] == 0xC9) cost += 6;     // AND #, CMP #
    else if (c[k] == 0xC5) cost += 9;                // CMP zero page
    else return left;
    if (k + 4 != len) return left;
  }
  if (((uintptr_t)c - n->base ^ ((uintptr_t)c - n->base + len)) & 0xFF00) cost += 3;
  if (took != cost || left <= 0) return left;
  if (at >= 0x2000 && (at != 0x2002 || n->seen != ((n->status & 0xE0) | (n->bus & 0x1F)))) return left;
  return left - (left - 1) / cost * cost;
}

// ---------- Unofficial instructions: rare, so small instead of fast ----------
static void oddOp(Nes *n, uint8_t op) {              // registers in n; n->pc is after the opcode
  uint8_t &a = n->a, &x = n->x, &y = n->y;
  auto next = [&]() -> uint32_t { uint32_t at = n->pc++; return at >= 0x2000 && at < 0x6000 ? at >> 8 : memRead(n, at); };
  auto nz = [&](uint8_t v) { n->p = (n->p & 0x7D) | (v & 0x80) | (v ? 0 : 2); };
  auto carry = [&](bool c) { n->p = (n->p & 0xFE) | c; };
  auto adc = [&](uint8_t m) {
    int t = a + m + (n->p & 1);
    n->p = (n->p & 0xBF) | ((~(a ^ m) & (a ^ t) & 0x80) >> 1);
    carry(t > 255); a = t; nz(a);
  };
  int group = op & 3, mode = op >> 2 & 7, kind = op >> 5;
  bool slow = group == 3 && kind != 4 && kind != 5;  // read, change, write
  int cycles = 2;
  uint32_t at = 0;
  bool usesY = group == 3 && (kind == 4 || kind == 5);   // those two groups index with Y instead of X
  if ((group == 2 && (mode == 0 || mode == 4 || mode == 6)) || (group == 0 && mode == 6)) {
    if (op == 0x82 || op == 0xC2 || op == 0xE2) next();  // NOP #
    else if (mode != 6) { n->jam = true; n->event = 1; }
    n->steal += 6;
    return;
  }
  auto indexed = [&](uint32_t from, uint8_t by) {
    at = (from + by) & 0xFFFF;
    if (slow || (group == 3 && kind == 4) || ((at ^ from) & 0xFF00)) cycles++;
  };
  auto pointer = [&](uint8_t z) { return (uint32_t)(n->ram[z] | n->ram[(uint8_t)(z + 1)] << 8); };
  switch (mode) {
    case 0: if (group == 3) { at = pointer(next() + x); cycles = 6; } else at = n->pc++; break;
    case 1: at = next(); cycles = 3; break;
    case 2: at = n->pc++; break;
    case 3: at = next(); at |= next() << 8; cycles = 4; break;
    case 4: cycles = 5; indexed(pointer(next()), y); break;
    case 5: at = (uint8_t)(next() + (usesY ? y : x)); cycles = 4; break;
    default: { uint32_t f = next(); f |= next() << 8; cycles = 4; indexed(f, mode == 6 || usesY ? y : x); }
  }
  if (slow && mode != 2) cycles += 2;
  n->steal += cycles * 3;
  if (group != 3) return;                            // NOPs that read
  if (mode == 2) {                                   // with a number
    uint8_t m = memRead(n, at);
    switch (kind) {
      case 0: case 1: a &= m; nz(a); carry(a >> 7); break;                                   // ANC
      case 2: a &= m; carry(a & 1); a >>= 1; nz(a); break;                                   // ALR
      case 3: a = (a & m) >> 1 | (n->p & 1) << 7; nz(a); carry(a >> 6 & 1);                  // ARR
              n->p = (n->p & 0xBF) | ((a ^ a << 1) & 0x40); break;
      case 4: a = x & m; nz(a); break;                                                       // XAA, not the same on every console
      case 5: a = x = m; nz(a); break;                                                       // LXA, the same
      case 6: { int t = (a & x) - m; carry(t >= 0); x = t; nz(x); break; }                   // AXS
      default: adc(~m);                                                                      // SBC again
    }
    return;
  }
  if (kind == 4) { if (mode != 4 && mode < 6) memWrite(n, at, a & x); return; }              // SAX; the unstable stores do nothing
  uint8_t m = memRead(n, at);
  if (kind == 5) {
    if (op == 0xBB) n->sp = a = x = m & n->sp; else a = x = m;                               // LAS, LAX
    nz(a);
    return;
  }
  uint8_t was = m, c = n->p & 1;
  switch (kind) {
    case 0: carry(m >> 7); m <<= 1; break;
    case 1: carry(m >> 7); m = m << 1 | c; break;
    case 2: carry(m & 1); m >>= 1; break;
    case 3: carry(m & 1); m = m >> 1 | c << 7; break;
    case 6: m--; break;
    default: m++;
  }
  if (at >= 0x8000) memWrite(n, at, was);
  if (at < 0x8000 || n->mapper != 1) memWrite(n, at, m);
  switch (kind) {
    case 0: a |= m; nz(a); break;
    case 1: a &= m; nz(a); break;
    case 2: a ^= m; nz(a); break;
    case 3: adc(m); break;
    case 6: carry(a >= m); nz(a - m); break;
    default: adc(~m);
  }
}

// ---------- The official instructions ----------
// nz holds the last result: zero if its low 8 bits are 0, negative if bit 7 or 8 is set.
#define NEXT do { if (left <= 0) goto out; if (pc >= end) goto edge; op = *pc++; goto *jump[op]; } while (0)
#define HERE ((uint32_t)((uintptr_t)pc - base))
#define GO(to) do { pc = codeAt(n, to); base = n->base; end = n->codeEnd; } while (0)
#define JUMP(to) do { uint32_t t_ = (to); const uint8_t *q = (const uint8_t *)(base + t_); \
  if (q >= n->codeStart && q < end) pc = q; else GO(t_); } while (0)
#define PUSH(v) (ram[0x100 | sp] = (v), sp = (sp - 1) & 255)
#define POP() (sp = (sp + 1) & 255, ram[0x100 | sp])
#define FLAGS(b) (((nz | nz >> 1) & 0x80) | (v ? 0x40 : 0) | 0x20 | (b) | id | ((nz & 255) ? 0 : 2) | c)
#define SETFLAGS(f) do { uint32_t f_ = (f); nz = (f_ & 0x80) << 1 | (~f_ >> 1 & 1); v = f_ & 0x40; id = f_ & 12; c = f_ & 1; } while (0)
#define WRITE(at, val) do { if ((at) < 0x2000) ram[(at) & 0x7FF] = (val); \
  else { ioWrite(n, at, val); if (n->event) goto event; } } while (0)

#define CROSS(from) if ((from ^ at) & 0xFF00) left -= 3
#define AT_ZP at = *pc++
#define AT_ZPX at = (*pc++ + x) & 255
#define AT_ZPY at = (*pc++ + y) & 255
#define AT_ABS at = pc[0] | pc[1] << 8; pc += 2
#define AT_ABI(i) m = pc[0] | pc[1] << 8; pc += 2; at = (m + i) & 0xFFFF
#define AT_IZX m = (*pc++ + x) & 255; at = ram[m] | ram[(m + 1) & 255] << 8
#define AT_IZY m = *pc++; m = ram[m] | ram[(m + 1) & 255] << 8; at = (m + y) & 0xFFFF

#define OP(code, cycles) o##code: left -= (cycles) * 3;
#define R_IMM(code, DO) OP(code, 2) m = *pc++; DO; NEXT;
#define R_ZP(code, DO) OP(code, 3) AT_ZP; m = ram[at]; DO; NEXT;
#define R_ZPX(code, DO) OP(code, 4) AT_ZPX; m = ram[at]; DO; NEXT;
#define R_ZPY(code, DO) OP(code, 4) AT_ZPY; m = ram[at]; DO; NEXT;
#define R_ABS(code, DO) OP(code, 4) AT_ABS; m = memRead(n, at); DO; NEXT;
#define R_ABI(code, i, DO) OP(code, 4) AT_ABI(i); CROSS(m); m = memRead(n, at); DO; NEXT;
#define R_IZX(code, DO) OP(code, 6) AT_IZX; m = memRead(n, at); DO; NEXT;
#define R_IZY(code, DO) OP(code, 5) AT_IZY; CROSS(m); m = memRead(n, at); DO; NEXT;
#define READS(imm, zp, zpx, ab, abx, aby, izx, izy, DO) R_IMM(imm, DO) R_ZP(zp, DO) R_ZPX(zpx, DO) R_ABS(ab, DO) \
  R_ABI(abx, x, DO) R_ABI(aby, y, DO) R_IZX(izx, DO) R_IZY(izy, DO)

#define LD(r) r = nz = m
#define AND nz = a &= m
#define ORA nz = a |= m
#define EOR nz = a ^= m
#define ADC do { uint32_t s_ = a + m + c; v = ~(a ^ m) & (a ^ s_) & 0x80; c = s_ >> 8; a = nz = s_ & 255; } while (0)
#define SBC m ^= 255; ADC
#define CMP(r) c = r >= m; nz = (r - m) & 255
#define BITS nz = (m & 0x80) << 1 | ((a & m) != 0); v = m & 0x40

#define ASL c = m >> 7; nz = m = m << 1 & 255
#define ROL m = m << 1 | c; c = m >> 8; nz = m &= 255
#define LSR c = m & 1; nz = m >>= 1
#define ROR m |= c << 8; c = m & 1; nz = m >>= 1
#define DEC nz = m = (m - 1) & 255
#define INC nz = m = (m + 1) & 255
// Only the first write of the two counts for mapper 1, so ROM addresses take the long way.
#define CHANGE(DO) if (at < 0x2000) { at &= 0x7FF; m = ram[at]; DO; ram[at] = m; } \
  else { m = memRead(n, at); if (at >= 0x8000) ioWrite(n, at, m); DO; if (at < 0x8000 || n->mapper != 1) ioWrite(n, at, m); if (n->event) goto event; } NEXT;
#define CHANGES(zp, zpx, ab, abx, DO) OP(zp, 5) AT_ZP; m = ram[at]; DO; ram[at] = m; NEXT; OP(zpx, 6) AT_ZPX; m = ram[at]; DO; ram[at] = m; NEXT; \
  OP(ab, 6) AT_ABS; CHANGE(DO) OP(abx, 7) AT_ABI(x); CHANGE(DO)
#define CHANGE_A(code, DO) OP(code, 2) m = a; DO; a = m; NEXT;
#define BRANCH(code, IF) OP(code, 2) at = *pc++; if (IF) goto taken; NEXT;
#define SET(code, DO) OP(code, 2) DO; NEXT;

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wpragmas"
#pragma GCC diagnostic ignored "-Wparentheses"
#ifdef __clang__
#pragma GCC diagnostic ignored "-Wgnu-label-as-value"
#endif
// Runs until the time given is used up. What is overrun (or left by DMA) comes off the next run.
static NES_HOT void cpuRun(Nes *n, int32_t dots) {
#define XX &&odd
  static const void *const jump[256] NES_HOT_DATA = {
    &&o00, &&o01, XX, XX, XX, &&o05, &&o06, XX, &&o08, &&o09, &&o0A, XX, XX, &&o0D, &&o0E, XX,
    &&o10, &&o11, XX, XX, XX, &&o15, &&o16, XX, &&o18, &&o19, XX, XX, XX, &&o1D, &&o1E, XX,
    &&o20, &&o21, XX, XX, &&o24, &&o25, &&o26, XX, &&o28, &&o29, &&o2A, XX, &&o2C, &&o2D, &&o2E, XX,
    &&o30, &&o31, XX, XX, XX, &&o35, &&o36, XX, &&o38, &&o39, XX, XX, XX, &&o3D, &&o3E, XX,
    &&o40, &&o41, XX, XX, XX, &&o45, &&o46, XX, &&o48, &&o49, &&o4A, XX, &&o4C, &&o4D, &&o4E, XX,
    &&o50, &&o51, XX, XX, XX, &&o55, &&o56, XX, &&o58, &&o59, XX, XX, XX, &&o5D, &&o5E, XX,
    &&o60, &&o61, XX, XX, XX, &&o65, &&o66, XX, &&o68, &&o69, &&o6A, XX, &&o6C, &&o6D, &&o6E, XX,
    &&o70, &&o71, XX, XX, XX, &&o75, &&o76, XX, &&o78, &&o79, XX, XX, XX, &&o7D, &&o7E, XX,
    XX, &&o81, XX, XX, &&o84, &&o85, &&o86, XX, &&o88, XX, &&o8A, XX, &&o8C, &&o8D, &&o8E, XX,
    &&o90, &&o91, XX, XX, &&o94, &&o95, &&o96, XX, &&o98, &&o99, &&o9A, XX, XX, &&o9D, XX, XX,
    &&oA0, &&oA1, &&oA2, XX, &&oA4, &&oA5, &&oA6, XX, &&oA8, &&oA9, &&oAA, XX, &&oAC, &&oAD, &&oAE, XX,
    &&oB0, &&oB1, XX, XX, &&oB4, &&oB5, &&oB6, XX, &&oB8, &&oB9, &&oBA, XX, &&oBC, &&oBD, &&oBE, XX,
    &&oC0, &&oC1, XX, XX, &&oC4, &&oC5, &&oC6, XX, &&oC8, &&oC9, &&oCA, XX, &&oCC, &&oCD, &&oCE, XX,
    &&oD0, &&oD1, XX, XX, XX, &&oD5, &&oD6, XX, &&oD8, &&oD9, XX, XX, XX, &&oDD, &&oDE, XX,
    &&oE0, &&oE1, XX, XX, &&oE4, &&oE5, &&oE6, XX, &&oE8, &&oE9, &&oEA, XX, &&oEC, &&oED, &&oEE, XX,
    &&oF0, &&oF1, XX, XX, XX, &&oF5, &&oF6, XX, &&oF8, &&oF9, XX, XX, XX, &&oFD, &&oFE, XX};

  int32_t left = n->left + dots;
  if (left <= 0 || n->jam) { n->left = n->jam ? 0 : left; return; }
  uint8_t *const ram = n->ram;
  uint32_t a = n->a, x = n->x, y = n->y, sp = n->sp, nz, v, c, id, op, at, m;
  const uint8_t *pc, *end, *loopAt = nullptr;
  int32_t loopLeft = 0;
  uintptr_t base;
  SETFLAGS(n->p);
  GO(n->pc);

look:                                                // anything waiting to interrupt?
  n->event = 0;
  if (n->nmi) { n->nmi = 0; m = 0xFFFA; }
  else if (n->irq && !(id & 4)) m = 0xFFFE;
  else NEXT;
  at = FLAGS(0);
interrupt:
  PUSH(HERE >> 8 & 255); PUSH(HERE & 255); PUSH(at);
  id |= 4;
  left -= 21;
  GO(memRead(n, m) | memRead(n, m + 1) << 8);
  NEXT;

event:                                               // a write switched banks, started DMA, raised an interrupt...
  left -= n->steal; n->steal = 0;
  GO(HERE);
  goto look;

edge:
  GO(HERE);
  if (left <= 0) goto out;
  op = *pc++;
  goto *jump[op];

taken: {
  int32_t off = (int8_t)at;
  const uint8_t *to = pc + off;
  left -= (HERE ^ (HERE + off)) & 0xFF00 ? 6 : 3;
  if (to < n->codeStart || to >= end) { GO(HERE + off); NEXT; }
  pc = to;
  if (off <= -4 && off >= -7) {                      // a waiting loop?
    op = *to;
    if (op == 0xA5 || op == 0xAD || op == 0x2C || op == 0x24 || op == 0xA6 || op == 0xA4) {
      if (loopAt == to) left = idleSkip(n, to, -off, left, loopLeft - left);
      loopAt = to; loopLeft = left;
    }
  }
  NEXT;
}

  READS(A9, A5, B5, AD, BD, B9, A1, B1, LD(a))
  READS(29, 25, 35, 2D, 3D, 39, 21, 31, AND)
  READS(09, 05, 15, 0D, 1D, 19, 01, 11, ORA)
  READS(49, 45, 55, 4D, 5D, 59, 41, 51, EOR)
  READS(69, 65, 75, 6D, 7D, 79, 61, 71, ADC)
  READS(E9, E5, F5, ED, FD, F9, E1, F1, SBC)
  READS(C9, C5, D5, CD, DD, D9, C1, D1, CMP(a))
  R_IMM(A2, LD(x)) R_ZP(A6, LD(x)) R_ZPY(B6, LD(x)) R_ABS(AE, LD(x)) R_ABI(BE, y, LD(x))
  R_IMM(A0, LD(y)) R_ZP(A4, LD(y)) R_ZPX(B4, LD(y)) R_ABS(AC, LD(y)) R_ABI(BC, x, LD(y))
  R_IMM(E0, CMP(x)) R_ZP(E4, CMP(x)) R_ABS(EC, CMP(x))
  R_IMM(C0, CMP(y)) R_ZP(C4, CMP(y)) R_ABS(CC, CMP(y))
  R_ZP(24, BITS) R_ABS(2C, BITS)

  OP(85, 3) AT_ZP; ram[at] = a; NEXT;
  OP(95, 4) AT_ZPX; ram[at] = a; NEXT;
  OP(8D, 4) AT_ABS; WRITE(at, a); NEXT;
  OP(9D, 5) AT_ABI(x); WRITE(at, a); NEXT;
  OP(99, 5) AT_ABI(y); WRITE(at, a); NEXT;
  OP(81, 6) AT_IZX; WRITE(at, a); NEXT;
  OP(91, 6) AT_IZY; WRITE(at, a); NEXT;
  OP(86, 3) AT_ZP; ram[at] = x; NEXT;
  OP(96, 4) AT_ZPY; ram[at] = x; NEXT;
  OP(8E, 4) AT_ABS; WRITE(at, x); NEXT;
  OP(84, 3) AT_ZP; ram[at] = y; NEXT;
  OP(94, 4) AT_ZPX; ram[at] = y; NEXT;
  OP(8C, 4) AT_ABS; WRITE(at, y); NEXT;

  CHANGES(06, 16, 0E, 1E, ASL)
  CHANGES(26, 36, 2E, 3E, ROL)
  CHANGES(46, 56, 4E, 5E, LSR)
  CHANGES(66, 76, 6E, 7E, ROR)
  CHANGES(C6, D6, CE, DE, DEC)
  CHANGES(E6, F6, EE, FE, INC)
  CHANGE_A(0A, ASL) CHANGE_A(2A, ROL) CHANGE_A(4A, LSR) CHANGE_A(6A, ROR)

  SET(AA, x = nz = a) SET(A8, y = nz = a) SET(8A, a = nz = x) SET(98, a = nz = y) SET(BA, x = nz = sp) SET(9A, sp = x)
  SET(E8, x = nz = (x + 1) & 255) SET(C8, y = nz = (y + 1) & 255) SET(CA, x = nz = (x - 1) & 255) SET(88, y = nz = (y - 1) & 255)
  SET(18, c = 0) SET(38, c = 1) SET(78, id |= 4) SET(B8, v = 0) SET(D8, id &= ~8u) SET(F8, id |= 8) SET(EA, )
  OP(58, 2) id &= ~4u; if (n->irq) goto look; NEXT;

  OP(48, 3) PUSH(a); NEXT;
  OP(68, 4) a = nz = POP(); NEXT;
  OP(08, 3) PUSH(FLAGS(0x10)); NEXT;
  OP(28, 4) m = POP(); SETFLAGS(m); if (n->irq) goto look; NEXT;

  BRANCH(10, !(nz & 0x180)) BRANCH(30, nz & 0x180) BRANCH(50, !v) BRANCH(70, v)
  BRANCH(90, !c) BRANCH(B0, c) BRANCH(D0, nz & 255) BRANCH(F0, !(nz & 255))

  OP(4C, 3)
    at = pc[0] | pc[1] << 8;
    if (at == HERE - 1 && left > 0) left -= (left - 1) / 9 * 9;            // jumps to itself: only an interrupt gets it out
    JUMP(at);
    NEXT;
  OP(6C, 5)                                          // the pointer does not cross a page
    at = pc[0] | pc[1] << 8;
    m = memRead(n, at);
    m |= memRead(n, (at & 0xFF00) | ((at + 1) & 255)) << 8;
    JUMP(m);
    NEXT;
  OP(20, 6)
    at = pc[0] | pc[1] << 8;
    m = HERE + 1;
    PUSH(m >> 8 & 255); PUSH(m & 255);
    JUMP(at);
    NEXT;
  OP(60, 6) m = POP(); m |= POP() << 8; JUMP((m + 1) & 0xFFFF); NEXT;
  OP(40, 6) at = POP(); SETFLAGS(at); m = POP(); m |= POP() << 8; JUMP(m); if (n->irq) goto look; NEXT;
  OP(00, 0) pc++; m = 0xFFFE; at = FLAGS(0x10); goto interrupt;

odd:
  n->a = a; n->x = x; n->y = y; n->sp = sp; n->p = FLAGS(0); n->pc = HERE;
  oddOp(n, op);
  a = n->a; x = n->x; y = n->y; sp = n->sp; SETFLAGS(n->p);
  left -= n->steal; n->steal = 0;
  GO(n->pc);
  if (n->jam) left = 0;
  if (n->event) goto look;
  NEXT;

out:
  n->left = left; n->pc = HERE;
  n->a = a; n->x = x; n->y = y; n->sp = sp; n->p = FLAGS(0);
}
#pragma GCC diagnostic pop
