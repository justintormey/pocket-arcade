// A second 6502, written for clearness and not speed, straight from the published instruction tables. The tests hold the fast one against it.
#pragma once
#include <stdint.h>
#include <string>

struct Slow {
  uint8_t mem[65536];                                // the test fills it in; RAM is repeated by where()
  uint16_t pc; uint8_t a, x, y, sp; bool N, V, D, I, Z, C;
  bool io;                                           // touched the registers: the test skips this one
  static int where(int at) { return at < 0x2000 ? at & 0x7FF : at; }
  uint8_t rd(int at) { at &= 0xFFFF; if (at >= 0x2000 && at < 0x6000) io = true; return mem[where(at)]; }
  void wr(int at, uint8_t v) { at &= 0xFFFF; if (at >= 0x2000 && at < 0x6000) io = true; else if (at < 0x8000) mem[where(at)] = v; }
  void push(uint8_t v) { mem[0x100 + sp--] = v; }
  uint8_t pop() { return mem[0x100 + ++sp]; }
  uint8_t flags(bool b) { return N << 7 | V << 6 | 0x20 | b << 4 | D << 3 | I << 2 | Z << 1 | C; }
  void setFlags(uint8_t f) { N = f >> 7; V = f >> 6 & 1; D = f >> 3 & 1; I = f >> 2 & 1; Z = f >> 1 & 1; C = f & 1; }
  uint8_t nz(uint8_t v) { N = v > 127; Z = v == 0; return v; }

  // One line for each 16 opcodes: name, way of addressing, cycles. A + means one more when a page is crossed.
  static const char *info(int op) {
    static const char *const T[256] = {
      "BRK - 7", "ORA (x 6", 0, 0, 0, "ORA z 3", "ASL z 5", 0, "PHP - 3", "ORA # 2", "ASL A 2", 0, 0, "ORA a 4", "ASL a 6", 0,
      "BPL r 2", "ORA y) 5+", 0, 0, 0, "ORA zx 4", "ASL zx 6", 0, "CLC - 2", "ORA ay 4+", 0, 0, 0, "ORA ax 4+", "ASL ax 7", 0,
      "JSR a 6", "AND (x 6", 0, 0, "BIT z 3", "AND z 3", "ROL z 5", 0, "PLP - 4", "AND # 2", "ROL A 2", 0, "BIT a 4", "AND a 4", "ROL a 6", 0,
      "BMI r 2", "AND y) 5+", 0, 0, 0, "AND zx 4", "ROL zx 6", 0, "SEC - 2", "AND ay 4+", 0, 0, 0, "AND ax 4+", "ROL ax 7", 0,
      "RTI - 6", "EOR (x 6", 0, 0, 0, "EOR z 3", "LSR z 5", 0, "PHA - 3", "EOR # 2", "LSR A 2", 0, "JMP a 3", "EOR a 4", "LSR a 6", 0,
      "BVC r 2", "EOR y) 5+", 0, 0, 0, "EOR zx 4", "LSR zx 6", 0, "CLI - 2", "EOR ay 4+", 0, 0, 0, "EOR ax 4+", "LSR ax 7", 0,
      "RTS - 6", "ADC (x 6", 0, 0, 0, "ADC z 3", "ROR z 5", 0, "PLA - 4", "ADC # 2", "ROR A 2", 0, "JMP i 5", "ADC a 4", "ROR a 6", 0,
      "BVS r 2", "ADC y) 5+", 0, 0, 0, "ADC zx 4", "ROR zx 6", 0, "SEI - 2", "ADC ay 4+", 0, 0, 0, "ADC ax 4+", "ROR ax 7", 0,
      0, "STA (x 6", 0, 0, "STY z 3", "STA z 3", "STX z 3", 0, "DEY - 2", 0, "TXA - 2", 0, "STY a 4", "STA a 4", "STX a 4", 0,
      "BCC r 2", "STA y) 6", 0, 0, "STY zx 4", "STA zx 4", "STX zy 4", 0, "TYA - 2", "STA ay 5", "TXS - 2", 0, 0, "STA ax 5", 0, 0,
      "LDY # 2", "LDA (x 6", "LDX # 2", 0, "LDY z 3", "LDA z 3", "LDX z 3", 0, "TAY - 2", "LDA # 2", "TAX - 2", 0, "LDY a 4", "LDA a 4", "LDX a 4", 0,
      "BCS r 2", "LDA y) 5+", 0, 0, "LDY zx 4", "LDA zx 4", "LDX zy 4", 0, "CLV - 2", "LDA ay 4+", "TSX - 2", 0, "LDY ax 4+", "LDA ax 4+", "LDX ay 4+", 0,
      "CPY # 2", "CMP (x 6", 0, 0, "CPY z 3", "CMP z 3", "DEC z 5", 0, "INY - 2", "CMP # 2", "DEX - 2", 0, "CPY a 4", "CMP a 4", "DEC a 6", 0,
      "BNE r 2", "CMP y) 5+", 0, 0, 0, "CMP zx 4", "DEC zx 6", 0, "CLD - 2", "CMP ay 4+", 0, 0, 0, "CMP ax 4+", "DEC ax 7", 0,
      "CPX # 2", "SBC (x 6", 0, 0, "CPX z 3", "SBC z 3", "INC z 5", 0, "INX - 2", "SBC # 2", "NOP - 2", 0, "CPX a 4", "SBC a 4", "INC a 6", 0,
      "BEQ r 2", "SBC y) 5+", 0, 0, 0, "SBC zx 4", "INC zx 6", 0, "SED - 2", "SBC ay 4+", 0, 0, 0, "SBC ax 4+", "INC ax 7", 0};
    return T[op];
  }

  int step() {                                       // one instruction; gives back its cycles
    io = false;
    std::string s = info(rd(pc++)), n = s.substr(0, 3), rest = s.substr(4), mode = rest.substr(0, rest.find(' ')), cyc = rest.substr(rest.find(' ') + 1);
    int cycles = cyc[0] - '0', at = 0, from = -1;
    auto word = [&](int p) { return rd(p) | rd(p + 1) << 8; };
    auto zword = [&](uint8_t z) { return rd(z) | rd((uint8_t)(z + 1)) << 8; };
    if (mode == "#" || mode == "r") at = pc++;
    else if (mode == "z") at = rd(pc++);
    else if (mode == "zx") at = (uint8_t)(rd(pc++) + x);
    else if (mode == "zy") at = (uint8_t)(rd(pc++) + y);
    else if (mode == "a") { at = word(pc); pc += 2; }
    else if (mode == "ax") { from = word(pc); at = (from + x) & 0xFFFF; pc += 2; }
    else if (mode == "ay") { from = word(pc); at = (from + y) & 0xFFFF; pc += 2; }
    else if (mode == "(x") at = zword(rd(pc++) + x);
    else if (mode == "y)") { from = zword(rd(pc++)); at = (from + y) & 0xFFFF; }
    else if (mode == "i") { int p = word(pc); pc += 2; at = rd(p) | rd((p & 0xFF00) | ((p + 1) & 255)) << 8; }
    if (cyc.size() > 1 && from >> 8 != at >> 8) cycles++;

    if (mode == "r") {
      bool go = n == "BPL" ? !N : n == "BMI" ? N : n == "BVC" ? !V : n == "BVS" ? V : n == "BCC" ? !C : n == "BCS" ? C : n == "BNE" ? !Z : Z;
      if (go) { int to = (pc + (int8_t)rd(at)) & 0xFFFF; cycles += to >> 8 == pc >> 8 ? 1 : 2; pc = to; }
      return cycles;
    }
    auto add = [&](uint8_t m) { int t = a + m + C, sg = (int8_t)a + (int8_t)m + C; V = sg < -128 || sg > 127; C = t > 255; a = nz(t); };
    auto cmp = [&](uint8_t r) { uint8_t m = rd(at); C = r >= m; nz(r - m); };
    auto change = [&](auto f) { uint8_t m = mode == "A" ? a : rd(at); m = nz(f(m)); if (mode == "A") a = m; else wr(at, m); };
    if (n == "LDA") a = nz(rd(at)); else if (n == "LDX") x = nz(rd(at)); else if (n == "LDY") y = nz(rd(at));
    else if (n == "STA") wr(at, a); else if (n == "STX") wr(at, x); else if (n == "STY") wr(at, y);
    else if (n == "AND") a = nz(a & rd(at)); else if (n == "ORA") a = nz(a | rd(at)); else if (n == "EOR") a = nz(a ^ rd(at));
    else if (n == "ADC") add(rd(at)); else if (n == "SBC") add(~rd(at));
    else if (n == "CMP") cmp(a); else if (n == "CPX") cmp(x); else if (n == "CPY") cmp(y);
    else if (n == "BIT") { uint8_t m = rd(at); N = m >> 7; V = m >> 6 & 1; Z = !(a & m); }
    else if (n == "ASL") change([&](uint8_t m) { C = m >> 7; return m * 2; });
    else if (n == "LSR") change([&](uint8_t m) { C = m & 1; return m / 2; });
    else if (n == "ROL") change([&](uint8_t m) { bool c = C; C = m >> 7; return m * 2 + c; });
    else if (n == "ROR") change([&](uint8_t m) { bool c = C; C = m & 1; return m / 2 + c * 128; });
    else if (n == "INC") change([&](uint8_t m) { return m + 1; }); else if (n == "DEC") change([&](uint8_t m) { return m - 1; });
    else if (n == "TAX") x = nz(a); else if (n == "TAY") y = nz(a); else if (n == "TXA") a = nz(x); else if (n == "TYA") a = nz(y);
    else if (n == "TSX") x = nz(sp); else if (n == "TXS") sp = x;
    else if (n == "INX") nz(++x); else if (n == "INY") nz(++y); else if (n == "DEX") nz(--x); else if (n == "DEY") nz(--y);
    else if (n == "CLC") C = 0; else if (n == "SEC") C = 1; else if (n == "CLI") I = 0; else if (n == "SEI") I = 1;
    else if (n == "CLD") D = 0; else if (n == "SED") D = 1; else if (n == "CLV") V = 0;
    else if (n == "PHA") push(a); else if (n == "PLA") a = nz(pop()); else if (n == "PHP") push(flags(true)); else if (n == "PLP") setFlags(pop());
    else if (n == "JMP") pc = at;
    else if (n == "JSR") { push((pc - 1) >> 8); push(pc - 1); pc = at; }
    else if (n == "RTS") { pc = pop(); pc |= pop() << 8; pc++; }
    else if (n == "RTI") { setFlags(pop()); pc = pop(); pc |= pop() << 8; }
    else if (n == "BRK") { pc++; push(pc >> 8); push(pc); push(flags(true)); I = true; pc = word(0xFFFE); }
    return cycles;
  }
};
