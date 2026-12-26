// NES core, cut down from nofrendo (see README.md for source, commit and licence).
// ROM bytes stay where they are; everything else is in one struct on the heap.
#pragma once
#include <stdint.h>

// Arduino builds most C++ for size, and the board build turns jump tables off; this core wants speed.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("O2", "jump-tables")
#endif

// The board build defines NES_IN_RAM: hot code and tables go to RAM, out of the small flash cache.
#ifdef NES_IN_RAM
#define NES_HOT __attribute__((section(".iram1.nes"), noinline))
#define NES_HOT_DATA __attribute__((section(".dram1.nes")))
#else
#define NES_HOT __attribute__((noinline))
#define NES_HOT_DATA
#endif
#define NES_COLD __attribute__((noinline, cold))

enum { NES_W = 224, NES_H = 172, NES_PRG_PAGE = 0x4000, NES_CHR_PAGE = 0x2000, NES_WRAM = 0x2000 };
enum : uint8_t { IRQ_MAPPER = 1, IRQ_FRAME = 2, IRQ_DMC = 4 };
enum Mirror : uint8_t { MIRROR_H, MIRROR_V, MIRROR_LOW, MIRROR_HIGH, MIRROR_FOUR };

struct Nes {
  // CPU. left counts down the cycles of this slice; hold keeps the rest when an instruction ends it early.
  int32_t left, hold;
  uint16_t pc;
  uint8_t a, x, y, s, p, i, d;
  uint8_t irq;                       // lines held low: IRQ_ bits
  bool nmi, jammed;
  uint8_t fetch[3];                  // an instruction that lies across two pages
  uintptr_t rd[32];                  // 2 KB pages: host address minus NES address, or 0 for registers
  uint8_t ram[0x800];

  // Picture unit
  uint8_t ctrl, mask, status, oamAddr, readBuf, fineX, bus;
  bool second, oddFrame, oamDirty, hitWait;
  uint16_t v, t;
  int16_t endDot, hitDot;            // endDot: where in the line this slice ends
  uint8_t dots;                      // dots owed to the CPU, under 3
  const uint8_t *chr[8];             // 1 KB pages
  uint8_t *nt[4];
  uint8_t palRam[32], color[64];     // color: pixel in line[] to NES colour
  uint8_t oam[256];
  uint8_t spriteCount[240], sprites[240][8];
  uint32_t lineBuf[68];              // 272 pixels
  uint8_t *px;                       // null: this frame is not drawn

  // Pad and sound registers
  uint8_t pad, padShift, strobe;
  uint8_t frameCtrl, step, soundOn, length[4], halt[4], dmcCtrl, dmcLen;
  int32_t frameClock, dmcClock;
  uint16_t dmcLeft;

  // Cartridge
  const uint8_t *prg, *chrRom;
  uint32_t prgSize, chrSize;
  uint8_t mapper, reg[16], shift;    // reg: meaning depends on the mapper
  uint8_t irqLatch, irqCount;
  bool irqReload, irqOn, battery, fourScreen;
  uint8_t wramDirty;                 // a bit for each 4 KB
  Mirror mirror;
  uint8_t *chrRam;                   // null when the game has CHR ROM
  uint8_t vram[0x1000], wram[NES_WRAM];
};

Nes *nesOpen(const uint8_t *rom);    // null: not enough memory. The header must have passed nesHeaderOk.
void nesClose(Nes *n);
void nesFrame(Nes &n, uint8_t pad, uint8_t *px);   // px: NES_W * NES_H colours 0..63, or null to skip drawing

// Between the core's own files
void cpuReset(Nes &n);
void cpuRun(Nes &n, int cycles);
uint8_t nesRead(Nes &n, uint32_t a);               // only for addresses with no page in rd
void nesWrite(Nes &n, uint32_t a, uint8_t v);      // 0x2000 and up
uint8_t ppuRead(Nes &n, uint32_t a);
void ppuWrite(Nes &n, uint32_t a, uint8_t v);
void mapStart(Nes &n);
void mapWrite(Nes &n, uint32_t a, uint8_t v);      // 0x8000 and up
void mapLine(Nes &n);                              // once a rendered line
void apuRun(Nes &n, int cycles);
