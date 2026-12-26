// The state of the console. Fields the busy code uses come first, where the chip reaches them cheaply.
#pragma once
#include <stdint.h>

#ifdef ESP_PLATFORM                                  // busy code and its tables in RAM instead of flash
#define NES_HOT __attribute__((section(".iram1.nes"), noinline))
#define NES_HOT_DATA __attribute__((section(".dram1.nes")))
#else
#define NES_HOT __attribute__((noinline))
#define NES_HOT_DATA
#endif
#define NES_INLINE inline __attribute__((always_inline))

const int NES_W = 224, NES_H = 172;                  // the reduced picture, see ppu.h
enum : uint8_t { IRQ_APU = 1, IRQ_DMC = 2, IRQ_MAPPER = 4 };

struct Nes {
  // CPU
  uintptr_t bank[8];                                 // where each 8 KB of CPU space is, less its address; 0: not plain memory
  uintptr_t base;                                    // code pointer = base + address, good from codeStart up to codeEnd
  const uint8_t *codeStart, *codeEnd;
  int32_t left, steal;                               // time in picture dots, 3 to a CPU cycle; steal: taken by sprite DMA
  uint16_t pc;
  uint8_t a, x, y, sp, p;
  uint8_t event, nmi, irq;                           // event: a write needs the CPU loop to look up; irq: IRQ_ bits
  bool jam;                                          // the game ran into an instruction that stops the console
  uint8_t patch[3];                                  // an instruction that crosses the end of a bank, put together
  // PPU
  uint16_t v, t;                                     // scroll and address, the usual yyy NN YYYYY XXXXX
  uint8_t fineX, second, ctrl, mask, status, seen, oamAt, bus, readBuf;
  bool palDirty, spritesDirty, odd;
  uint8_t palBank;                                   // which 64 colors of pal new lines use, times 64
  uint8_t overLine;                                  // first line with more than 8 sprites
  const uint8_t *chr[8], *nt[4];                     // 1 KB each
  // Mapper
  uint8_t mapper, shift, shiftN, reg[8], sel, control, chrA, chrB, prgBank;
  uint8_t irqLatch, irqCount; bool irqReload, irqOn;
  // Sound registers that games look at
  uint8_t length[4], halt, soundOn, frameMode, dmcCtrl, dmcLen; bool half;
  int32_t apuLeft, dmcLeft;
  // Pad
  uint8_t pad, padShift, strobe;

  const uint8_t *prgRom, *chrRom;
  uint32_t prgSize, chrSize;
  uint8_t *chrRam;                                   // 8 KB, null if the game has CHR ROM
  bool fourScreen;
  bool wrote; uint8_t unsaved;                       // cartridge RAM changed: just now, and which 4 KB blocks
  uint8_t pals[32], oam[256];
  uint32_t line[66];                                 // the line being drawn, before it is reduced
  uint8_t spare[NES_W];
  uint8_t sprCount[240], sprList[240][8];
  uint32_t spread[4][256];                           // [colors][high bits, low bits of 4 pixels] -> 4 pixels
  uint8_t ram[0x800], vram[0x1000], wram[0x2000];
};
