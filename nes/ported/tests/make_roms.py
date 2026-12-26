#!/usr/bin/env python3
# Our own NES games for the tests and the speed sketch. Nothing here comes from any real game.
# make_roms.py <out folder> [<roms.h for the bench>]
import sys, pathlib
from asm import assemble, ines

FONT = dict(zip('ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789', '''
eHHVHHH uHHuHHu eHggHe0 uHHHHHu vggugguv vggugggg eHgnHHe HHHvHHH e444444e 1111HHe HihkhiH ggggggv HrllHHH HpplnnH eHHHHHe uHHuggg
eHHHliD uHHukiH eHge1He v444444 HHHHHHe HHHHHa4 HHHllrH HHa4aHH HHa4444 v1248gv eHnlpHe 4c4444e eH1248v v1211He 26aiv22 vgu11He
68guHHe v124888 eHHeHHe eHHf12c'''.split()))
DIGITS = '0123456789abcdefghijklmnopqrstuv'

def glyph(c):       # 5 wide and 7 high, strokes one pixel thick
    s = FONT[c]
    rows = [int(ch.lower(), 32) if ch in DIGITS else {'H': 17, 'D': 13}.get(ch, 0) for ch in s]
    return bytes((r << 2) & 255 for r in (rows + [0] * 8)[:7]) + b'\0'

def tile(rows):     # eight strings of the digits 0..3
    return bytes(sum((int(r[i]) & 1) << (7 - i) for i in range(8)) for r in rows) + bytes(sum((int(r[i]) >> 1) << (7 - i) for i in range(8)) for r in rows)

BLANK = tile(['0' * 8] * 8)
SOLID = tile(['1' * 8] * 8)
BRICK = tile(['11111110', '12222230', '12222230', '33333330', '11101111', '22301222', '22301222', '33303333'])
BALL = tile(['00111100', '01222210', '12322221', '12222221', '12222221', '12222231', '01222210', '00111100'])
ARROW = tile(['30000000', '33000000', '32300000', '32230000', '32223000', '33333300', '00000000', '00000000'])   # shows a wrong flip

def chars(extra=()):
    c = bytearray(0x2000)
    for i, t in enumerate([BLANK, SOLID, BRICK, BALL, ARROW, *extra]): c[i * 16:i * 16 + 16] = t
    for i, ch in enumerate('0123456789'): c[(0x30 + i) * 16:(0x30 + i) * 16 + 8] = glyph(ch)
    for i in range(26): c[(0x41 + i) * 16:(0x41 + i) * 16 + 8] = glyph(chr(0x41 + i))
    c[0x1000:0x2000] = c[0:0x1000]
    return bytes(c)

START = '''
reset:
  sei
  cld
  ldx #$ff
  txs
  inx
  stx $2000
  stx $2001
  lda #$40
  sta $4017
wait1:
  bit $2002
  bpl wait1
clear:
  lda #0
  sta $00,x
  sta $0300,x
  lda #$f8
  sta $0200,x
  inx
  bne clear
wait2:
  bit $2002
  bpl wait2
  lda #$3f
  sta $2006
  lda #0
  sta $2006
  tax
colors:
  lda palette,x
  sta $2007
  inx
  cpx #32
  bne colors
'''
PALETTE = '''
palette:
  .db $0f,$30,$16,$27, $0f,$21,$11,$01, $0f,$2a,$1a,$0a, $0f,$28,$18,$08
  .db $0f,$30,$16,$27, $0f,$21,$11,$01, $0f,$2a,$1a,$0a, $0f,$25,$15,$05
'''
FILL = '''            ; both screens: rows of bricks and gaps, with palettes in a pattern
  lda #$20
  sta $2006
  lda #0
  sta $2006
  ldy #8
  ldx #0
fill:
  txa
  and #$24
  beq fill1
  lda #2
fill1:
  sta $2007
  inx
  bne fill
  dey
  bne fill
'''
def text(row, col, words, screen=0x2000):
    at = screen + row * 32 + col
    return f'  lda #{at >> 8}\n  sta $2006\n  lda #{at & 255}\n  sta $2006\n' + ''.join(
        f'  lda #{ord(c) if c != " " else 0}\n  sta $2007\n' for c in words)
SHOW = '''
  lda #0
  sta $2005
  sta $2005
  lda #$80
  sta $2000
  lda #$1e
  sta $2001
'''
READ_PAD = '''
  lda #1
  sta $4016
  lsr a
  sta $4016
  ldx #8
padbit:
  lda $4016
  lsr a
  ror $10
  dex
  bne padbit
'''

def prg(src, banks=1, fill=0):
    """The program in the last 16 KB, with its vectors. Labels reset, nmi and irq must exist."""
    code, names = assemble(src, 0xC000)
    assert len(code) <= 0x3FFA, len(code)
    out = bytearray([fill]) * (banks * 0x4000 - 0x4000) + code + bytes(0x3FFA - len(code))
    for v in ('nmi', 'reset', 'irq'): out += bytes([names[v] & 255, names[v] >> 8])
    return out

# A still page of text, one ball that follows the pad, and a wait for the next frame: about as light as games get.
LIGHT = START + text(4, 6, 'ONE PIXEL STROKES') + text(6, 2, 'ABCDEFGHIJKLMNOPQRSTUVWXYZ') + text(8, 2, '0123456789 0123456789') \
  + ''.join(text(10 + i, 2, 'THIN TEXT ROW ' + str(i % 10)) for i in range(4)) + '''
  lda #120
  sta $0200
  sta $0203
  lda #3
  sta $0201
  lda #1
  sta $0202
''' + SHOW + '''
loop:
  lda $20
same:
  cmp $20
  beq same
  jmp loop
nmi:
  pha
  txa
  pha
  lda #2
  sta $4014
''' + READ_PAD + '''
  lda $10
  and #$80
  beq notright
  inc $0203
notright:
  lda $10
  and #$40
  beq notleft
  dec $0203
notleft:
  lda $10
  and #$10
  beq notup
  dec $0200
notup:
  lda $10
  and #$20
  beq notdown
  inc $0200
notdown:
  inc $20
  pla
  tax
  pla
irq:
  rti
''' + PALETTE

# The whole screen scrolls both ways under 64 moving sprites, and the program never rests: about as heavy as games get.
HEAVY = START + FILL + SHOW + '''
  ldx #0
place:
  txa
  asl a
  asl a
  tay
  txa
  asl a
  asl a
  asl a
  sta $0203,y
  txa
  and #$38
  asl a
  asl a
  adc #20
  sta $0200,y
  lda #3
  sta $0201,y
  txa
  and #3
  sta $0202,y
  inx
  cpx #64
  bne place
busy:
  ldy #0
  lda #<table
  sta $30
  lda #>table
  sta $31
sum:
  lda ($30),y
  clc
  adc $32
  sta $32
  eor $0300,y
  sta $0300,y
  lda $33
  adc #0
  sta $33
  jsr sub
  iny
  bne sum
  inc $34
  jmp busy
sub:
  ldx $32
  lda table,x
  lsr a
  bcc even
  eor #$b4
even:
  sta $35
  rts
nmi:
  pha
  txa
  pha
  tya
  pha
  lda #2
  sta $4014
  inc $20
  lda $20
  sta $2005
  lsr a
  cmp #240
  bcc fine
  lda #0
fine:
  sta $2005
  ldy #0
move:
  lda $0200,y
  clc
  adc #1
  sta $0200,y
  lda $0203,y
  adc #1
  sta $0203,y
  iny
  iny
  iny
  iny
  bne move
''' + READ_PAD + '''
  pla
  tay
  pla
  tax
  pla
irq:
  rti
table:
''' + '\n'.join('  .db ' + ','.join(str((i * 37 + j * 91) & 255) for j in range(16)) for i in range(16)) + PALETTE
HEAVY = HEAVY.replace('#<table', '#table&255').replace('#>table', '#table>>8')

# A still bar on top, and the playfield below it scrolls: the program waits for the sprite 0 hit.
SPLIT = START + FILL + text(1, 2, 'SCORE 001234') + text(2, 0, 'A' * 32) + '''
  lda #14          ; sprite 0 covers lines 15 to 22 and meets the row of letters
  sta $0200
  lda #1
  sta $0201
  lda #0
  sta $0202
  lda #100
  sta $0203
''' + SHOW + '''
loop:
  jmp loop
nmi:
  lda #2
  sta $4014
  lda #0
  sta $2005
  sta $2005
  lda #$80
  sta $2000
gone:
  bit $2002
  bvs gone
hit:
  inc $22          ; counts how long the wait was
  bit $2002
  bvc hit
  ldx #30          ; to the end of the letters
line:
  dex
  bne line
  inc $20
  lda $20
  sta $2005
  sta $2005
irq:
  rti
''' + PALETTE

# Two arrows for each flip, one in front of a brick wall and one behind it; left edge, right edge and nine in a row.
def sprites(tall):
    o = []
    for i in range(4):
        o += [40, 4, i << 6, 40 + i * 24, 80, 4, i << 6 | 0x21, 41 + i * 24]
    o += [120, 3, 0, 0, 120, 3, 0, 252]
    for i in range(10): o += [150, 3, i & 3, 60 + i * 9]
    o += [100, 3, 0x20, 100, 100, 3, 1, 103]      # the first, behind the wall, still keeps the second out
    return START + FILL + '''
  ldx #0
copy:
  lda list,x
  sta $0200,x
  inx
  cpx #''' + str(len(o)) + '''
  bne copy
''' + SHOW + ('  lda #$a0\n  sta $2000\n' if tall else '') + '''
loop:
  jmp loop
nmi:
  lda #2
  sta $4014
  lda $2002
  sta $21
  lda #0
  sta $2005
  sta $2005
irq:
  rti
list:
  .db ''' + ','.join(map(str, o)) + PALETTE

# Reads the pad nine times each frame: $10 the eight buttons, $11 the ninth read, $12 every state seen, or-ed.
PAD = START + SHOW + '''
loop:
  jmp loop
nmi:
''' + READ_PAD + '''
  lda $4016
  sta $11
  lda $10
  ora $12
  sta $12
  inc $20
irq:
  rti
''' + PALETTE

# Banks. The test pokes the mapper and looks at $xFF0 of each window, where every 8 KB of PRG holds its number.
def banked(mapper, banks, chr_banks):
    p = prg(START + SHOW + 'loop:\n  jmp loop\nnmi:\n  inc $20\nirq:\n  rti\n' + PALETTE, banks)
    p = bytearray(p)
    if mapper == 1 and banks > 16: p[16 * 0x4000 - 0x4000:16 * 0x4000] = p[-0x4000:]
    for b in range(banks * 2): p[b * 0x2000 + 0x1FF0] = b
    c = bytearray(chr_banks * 0x2000)
    for k in range(chr_banks * 8): c[k * 0x400:(k + 1) * 0x400] = bytes([k]) * 0x400
    return ines(mapper, p, c)

# Mapper 4: the line counter splits the screen three times, each part with its own scroll and its own CHR bank.
MMC3 = START + FILL + '''
  lda #0
  sta $8000
  sta $8001        ; background bank 0
  lda #0
  sta $a000
''' + SHOW + '''
  lda #$88         ; sprites from the upper half, so the line counter has its clock
  sta $2000
  cli
loop:
  lda $20
  beq loop
  jmp loop
nmi:
  pha
  lda #2
  sta $4014
  lda #0
  sta $21
  sta $2005
  sta $2005
  sta $8000
  sta $8001
  lda #63
  sta $c000
  sta $c001
  sta $e000
  sta $e001
  inc $20
  pla
  rti
irq:
  pha
  sta $e000
  sta $e001
  inc $21
  inc $22
  lda $21
  asl a
  asl a
  sta $2005
  sta $2005
  lda $21
  and #1
  asl a
  asl a
  asl a
  pha
  lda #0
  sta $8000
  pla
  sta $8001
  pla
  rti
''' + PALETTE

def main():
    out = pathlib.Path(sys.argv[1])
    out.mkdir(exist_ok=True)
    c = chars()
    other = bytearray(c)                           # the same tiles with swapped colours
    for t in range(0, 0x2000, 16): other[t:t + 8], other[t + 8:t + 16] = c[t + 8:t + 16], c[t:t + 8]
    roms = {
        'light': ines(0, prg(LIGHT), c), 'heavy': ines(0, prg(HEAVY), c, vertical=True), 'split': ines(0, prg(SPLIT), c, vertical=True),
        'sprites': ines(0, prg(sprites(False)), c), 'tall': ines(0, prg(sprites(True)), c), 'pad': ines(0, prg(PAD), c, battery=True),
        'mmc3': ines(4, prg(MMC3, 2), c + bytes(other)),
        'banks1': banked(1, 16, 4), 'banks1big': banked(1, 32, 0), 'banks2': banked(2, 8, 0), 'banks3': banked(3, 2, 4), 'banks4': banked(4, 8, 8),
    }
    for name, data in roms.items(): (out / f'{name}.nes').write_bytes(data)
    if len(sys.argv) > 2:
        with open(sys.argv[2], 'w') as f:
            f.write('// Made by tests/make_roms.py: our own two games, one light and one heavy.\n#pragma once\n#include <stdint.h>\n')
            for name in ('light', 'heavy'):
                d = roms[name]
                f.write(f'const uint8_t {name.upper()}_ROM[{len(d)}] = {{\n' + ''.join(','.join(map(str, d[i:i + 32])) + ',\n' for i in range(0, len(d), 32)) + '};\n')
main()
