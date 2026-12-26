#!/usr/bin/env python3
"""Makes our own test games in roms/. What each one shows is in ../README.md."""
import os, random, sys
from asm import assemble

# ---------- Tiles: 0 empty, 1-3 plain, 4 brick, 5 ball, 6 checks, 8-15 shades of noise, letters at their ASCII place ----------
FONT = {'0': '3e63676f7b733e', '1': '0c1c0c0c0c0c3f', '2': '3e63031e30607f', '3': '3e63031e03633e', '4': '060e1e36667f06', '5': '7f607e0303633e',
        '6': '1e30607e63633e', '7': '7f63060c181818', '8': '3e63633e63633e', '9': '3e63633f03063c', 'A': '1c36637f636363', 'B': '7e63637e63637e',
        'C': '1e33606060331e', 'D': '7c66636363667c', 'E': '7f60607e60607f', 'F': '7f60607e606060', 'G': '1f30606763331f', 'H': '6363637f636363',
        'I': '3f0c0c0c0c0c3f', 'K': '63666c787c6e67', 'L': '6060606060607f', 'M': '63777f7f6b6363', 'N': '63737b7f6f6763', 'O': '3e63636363633e',
        'P': '7e6363637e6060', 'R': '7e6363677c6e67', 'S': '3c66603e03633e', 'T': '3f0c0c0c0c0c0c', 'U': '6363636363633e', 'V': '636363773e1c08',
        'W': '63636b7f7f7763', 'X': '63773e1c3e7763', 'Y': '3333331e0c0c0c', 'Z': '7f070e1c38707f', '.': '00000000001818', '-': '0000003e000000'}
THIN = {'0': '7e42424242427e', '1': '08182808 08083e', '2': '7e02027e40407e', '3': '7e02023e02027e', '8': '7e42427e42427e', 'E': '7e40407c40407e',
        'A': '18244242 7e4242', 'S': '3e40403c02027c', 'M': '42665a42424242', 'N': '4262524a464242', 'W': '424242425a6642'}
def tile(rows): return bytes(sum((c & 1) << 7 - x for x, c in enumerate(r)) for r in rows) + bytes(sum((c >> 1) << 7 - x for x, c in enumerate(r)) for r in rows)
def tiles(seed=1):
    r = random.Random(seed)
    c = bytearray(4096)
    def put(i, rows): c[i * 16:i * 16 + 16] = tile(rows)
    for i in (1, 2, 3): put(i, [[i] * 8] * 8)
    put(4, [[1 if y % 4 == 3 or (x + y // 4 * 4) % 8 == 7 else 2 for x in range(8)] for y in range(8)])
    put(5, [[(3 if (x - 2) ** 2 + (y - 2) ** 2 < 4 else 1) if (x - 3.5) ** 2 + (y - 3.5) ** 2 < 15 else 0 for x in range(8)] for y in range(8)])
    put(6, [[(x + y) % 2 * 3 for x in range(8)] for y in range(8)])
    for i in range(8, 16): put(i, [[r.randrange(4) for x in range(8)] for y in range(8)])
    for f, up in ((FONT, 0), (THIN, 128)):
        for k, v in f.items():
            b = bytes.fromhex(v) + b'\0'
            c[(ord(k) + up) * 16:(ord(k) + up) * 16 + 16] = b + b
    return bytes(c)

def ines(mapper, prg, chr=b'', flags=0):
    return bytes([78, 69, 83, 26, len(prg) // 16384, len(chr) // 8192, (mapper & 15) << 4 | flags, mapper & 0xF0]) + bytes(8) + prg + chr

# ---------- Start-up shared by all: waits for the picture unit, sets colors, clears the screen ----------
BOOT = '''
nmis = $10
reset:
  sei
  cld
  ldx #$ff
  txs
  lda #0
  sta $2000
  sta $2001
  lda #$40
  sta $4017
w1:
  bit $2002
  bpl w1
w2:
  lda $2002
  bpl w2
  lda #$3f
  sta $2006
  lda #0
  sta $2006
  tax
c1:
  lda colors,x
  sta $2007
  inx
  cpx #32
  bne c1
  lda #$20
  sta $2006
  ldy #8
  lda #0
  sta $2006
  tax
c2:
  sta $2007
  inx
  bne c2
  dey
  bne c2
  lda #$f0
c3:
  sta $200,x
  inx
  bne c3
'''
COLORS = '''
colors:
  .db $0f,$16,$27,$30, $0f,$11,$21,$30, $0f,$1a,$2a,$30, $0f,$04,$14,$30
  .db $0f,$16,$26,$30, $0f,$1a,$2a,$30, $0f,$11,$21,$30, $0f,$17,$27,$37
'''
def text(where, words): return f'''
  lda #hi({where})
  sta $2006
  lda #lo({where})
  sta $2006
''' + ''.join(f'  lda #{ord(c) if c != " " else 0}\n  sta $2007\n' for c in words)
SHOW = '''
  lda #$20
  sta $2006
  lda #{0}
  sta $2006
  lda <{1}
  jsr hex
'''
HEX = '''
hex:
  pha
  lsr a
  lsr a
  lsr a
  lsr a
  tax
  lda digits,x
  sta $2007
  pla
  and #15
  tax
  lda digits,x
  sta $2007
  rts
digits:
  .db $30,$31,$32,$33,$34,$35,$36,$37,$38,$39,$41,$42,$43,$44,$45,$46
'''
SHOWN = '''
  lda #0
  sta $2005
  sta $2005
  lda #$80
  sta $2000
  lda #$1e
  sta $2001
'''
VECTORS = '\n.org $fffa\n.dw nmi,reset,irq\n'
def prg32(src, irq='\nirq:\n  rti\n'):
    p = bytearray(32768)
    assemble('.org $8000\n' + src + irq + COLORS + VECTORS, 0x8000, p, off=0x8000)
    return bytes(p)

# ---------- light: a quiet puzzle game. Text, a few sprites, waits for the next frame in a short loop ----------
READ_PAD = '''
readpad:
  lda #1
  sta $4016
  lsr a
  sta $4016
  ldx #8
rp1:
  lda $4016
  lsr a
  rol <$20
  dex
  bne rp1
  rts
'''
light = BOOT + text('$2082', 'LIGHT TEST 0123456789') + text('$20c2', 'EAMNSW THIN') + \
    text('$2102', ''.join(chr(ord(c) + 128) for c in '01238EASMNW')) + text('$2142', '\x04' * 28) + text('$2362', '\x01\x02\x03\x04\x05\x06') + '''
  lda #100
  sta <$21
  sta <$22
''' + SHOWN + '''
loop:
  lda <nmis
same:
  cmp <nmis
  beq same
  jsr readpad
  lda <$20
  lsr a
  bcc n1
  inc <$21
n1:
  lsr a
  bcc n2
  dec <$21
n2:
  lsr a
  bcc n3
  inc <$22
n3:
  lsr a
  bcc n4
  dec <$22
n4:
  lda <$22
  sta $200
  lda #5
  sta $201
  lda #0
  sta $202
  lda <$21
  sta $203
  ldx #0
s1:
  txa
  asl a
  clc
  adc <nmis
  sta $207,x
  lda #150
  sta $204,x
  lda #5
  sta $205,x
  lda #1
  sta $206,x
  inx
  inx
  inx
  inx
  cpx #28
  bne s1
  jmp loop
nmi:
  pha
  txa
  pha
  inc <nmis
  lda #2
  sta $4014
''' + SHOW.format('$41', 'nmis') + SHOW.format('$45', '$20') + '''
  lda #0
  sta $2005
  sta $2005
  pla
  tax
  pla
  rti
''' + READ_PAD + HEX

# ---------- heavy: never rests. Mapper 4, split scrolling by line interrupt, 64 sprites, nonstop work with every kind of address ----------
heavy = BOOT + '''
  ldx #0
  ldx #7
b2:
  stx $8000
  lda banks,x
  sta $8001
  dex
  bpl b2
  lda #0
  sta $a000
  lda #$20
  sta $2006
  lda #0
  sta $2006
  ldy #8
  ldx #0
b3:
  txa
  eor <$30
  adc <$31
  sta <$30
  and #7
  ora #8
  sta $2007
  inc <$31
  inx
  bne b3
  dey
  bne b3
''' + text('$2042', 'HEAVY') + '''
  ldx #0
b4:
  txa
  sta $200,x
  sta $201,x
  sta $203,x
  asl a
  asl a
  adc #40
  sta $200,x
  lda #5
  sta $201,x
  txa
  lsr a
  lsr a
  and #$e3
  sta $202,x
  inx
  inx
  inx
  inx
  bne b4
  lda #lo(data)
  sta <$40
  lda #hi(data)
  sta <$41
  lda #0
  sta <$42
  lda #4
  sta <$43
  cli
''' + SHOWN + '''
work:
  ldy #0
work1:
  lda ($40),y
  clc
  adc $300,y
  sta $300,y
  eor ($42),y
  sta ($42),y
  tax
  lda $a000,x
  ror a
  rol <$32
  adc <$33
  sta <$33
  bcc work2
  inc $500,x
work2:
  lda $300,x
  cmp <$33
  bne work3
  dec <$34
work3:
  jsr small
  iny
  bne work1
  inc <$35
  jmp work
small:
  pha
  lda <$32
  and #15
  tax
  lda $c000,x
  sta $600,x
  pla
  rts
nmi:
  pha
  txa
  pha
  inc <nmis
  ldx #0
m1:
  inc $203,x
  inx
  inx
  inx
  inx
  bne m1
  lda #2
  sta $4014
''' + SHOW.format('$4a', '$35') + '''
  lda #0
  sta $2005
  sta $2005
  sta $e000
  lda #24
  sta $c000
  sta $c001
  sta $e001
  lda #$88
  sta $2000
  pla
  tax
  pla
  rti
irq:
  pha
  sta $e000
  lda <nmis
  sta $2005
  lda #15
  sta $c000
  sta $c001
  sta $e001
  inc <$36
  pla
  rti
banks:
  .db 0,2,4,5,6,7,0,1
''' + HEX

def heavy_rom():
    p = bytearray(random.Random(3).randbytes(8 * 8192))
    assemble('.org $e000\n' + heavy + COLORS + '\ndata:\n  .db ' + ','.join(str(i * 7 & 255) for i in range(256)) + VECTORS, 0xE000, p, off=0xE000 - 7 * 8192)
    return ines(4, bytes(p), tiles() + tiles(2))

# ---------- scroll: sprite 0 marks the end of a still top bar; the rest slides over both screens ----------
def scroll(vertical):
    return BOOT + text('$2042', 'STILL BAR') + text('$2061', '\x01' * 30) + ''.join(text(f'${0x20a0 + i * 0x60:x}', '\x04\x06' * 4 + 'LEFT ' + str(i)) for i in range(8)) + \
        ''.join(text(f'${(0x24a0 if vertical else 0x28a0) + i * 0x60:x}', '\x02\x03' * 6 + 'OTHER ' + str(i)) for i in range(8)) + '''
  lda #22
  sta $200
  lda #1
  sta $201
  lda #0
  sta $202
  lda #120
  sta $203
''' + SHOWN + '''
stay:
  jmp stay
nmi:
  inc <nmis
  lda #2
  sta $4014
  lda #0
  sta $2005
  sta $2005
v1:
  bit $2002
  bvs v1
v2:
  bit $2002
  bvc v2
  ldx #20
v3:
  dex
  bne v3
  lda <nmis
  sta $2005
  sta $2005
  rti
'''

# ---------- banks: each bank says its number; the game reads them all through the mapper and counts right and wrong ----------
def bank_rom(mapper, prg16, chr8, switch, count, flags=0):
    """switch: code that puts 16 KB bank number A at 0x8000. Bank number at 0x8000 (and 0xA000 for the other half)."""
    p = bytearray(prg16 * 16384)
    for b in range(prg16): p[b * 16384] = p[b * 16384 + 8192] = b
    code = BOOT + switch['init'] + '''
  lda #0
  sta <$30
  sta <$31
  sta <$32
t1:
  lda <$32
  jsr switch
  lda $8000
  cmp <$32
  bne bad
  lda $a000
  cmp <$32
  bne bad
  inc <$30
  jmp t2
bad:
  inc <$31
t2:
  inc <$32
  lda <$32
  cmp #''' + str(count) + '''
  bne t1
''' + switch.get('chr', '') + text('$2082', 'BANKS') + SHOWN + '''
stay:
  jmp stay
nmi:
  inc <nmis
''' + SHOW.format('$a2', '$30') + SHOW.format('$a6', '$31') + SHOW.format('$aa', 'nmis') + '''
  lda #0
  sta $2005
  sta $2005
irq:
  rti
''' + HEX + switch['code'] + COLORS
    assemble('.org $e000\n' + code + VECTORS, 0xE000, p, off=0x10000 - len(p))
    chr = b''.join(tiles(i) + tiles(i + 50) for i in range(chr8))
    chr = bytearray(chr)
    for i in range(chr8 * 8): chr[i * 1024 + 7] = i       # the 8th byte of each 1 KB is its number
    return ines(mapper, bytes(p), bytes(chr), flags)

M1 = '''
put:
  sta $8000
  lsr a
  sta $8000
  lsr a
  sta $8000
  lsr a
  sta $8000
  lsr a
  sta $8000
  rts
'''
def m1write(reg): return '\n'.join(f'  sta {reg}\n  lsr a' for _ in range(5))
PEEK = lambda at, to: f'''
  lda #{at >> 8}
  sta $2006
  lda #{at & 255}
  sta $2006
  lda $2007
  lda $2007
  sta <{to}
'''
mmc1 = dict(init='  lda #$80\n  sta $8000\n  lda #$1e\n' + m1write('$8000'), code='switch:\n' + m1write('$e000') + '\n  rts\n',
            chr='  lda #5\n' + m1write('$a000') + '\n  lda #2\n' + m1write('$c000') + PEEK(7, '$33') + PEEK(0x1007, '$34') + '  lda #0\n' + m1write('$a000') + '\n')
uxrom = dict(init='', code='switch:\n  sta $c000\n  rts\n')
cnrom = dict(init='', code='switch:\n  rts\n', chr='  lda #2\n  sta $8000\n' + PEEK(7, '$33') + '  lda #3\n  sta $8000\n' + PEEK(0x1007, '$34') + '  lda #0\n  sta $8000\n')
mmc3 = dict(init='', code='''
switch:
  asl a
  ldx #6
  stx $8000
  sta $8001
  ora #1
  inx
  stx $8000
  sta $8001
  rts
''', chr=''.join(f'  lda #{r}\n  sta $8000\n  lda #{v}\n  sta $8001\n' for r, v in ((0, 0), (1, 2), (2, 9), (3, 5), (4, 6), (5, 12))) + PEEK(0x1007, '$33') + PEEK(0x1C07, '$34')
    + '  lda #2\n  sta $8000\n  lda #4\n  sta $8001\n')

def uxrom_rom():                                     # draws with tiles it copies into CHR RAM itself
    rom = bytearray(bank_rom(2, 8, 0, dict(uxrom, chr='''
  lda #6
  jsr switch
  lda #0
  sta $2006
  sta $2006
  sta <$40
  lda #$81
  sta <$41
  ldy #0
  ldx #16
u1:
  lda ($40),y
  sta $2007
  iny
  bne u1
  inc <$41
  dex
  bne u1
'''), 7))
    rom[16 + 6 * 16384 + 256:16 + 6 * 16384 + 256 + 4096] = tiles()
    return bytes(rom)

ROMS = {
    'light': lambda: ines(0, prg32(light), tiles() + tiles(2)),
    'heavy': heavy_rom,
    'scroll-v': lambda: ines(0, prg32(scroll(True)), tiles() + tiles(2), 1),
    'scroll-h': lambda: ines(0, prg32(scroll(False)), tiles() + tiles(2)),
    'mapper1': lambda: bank_rom(1, 16, 4, mmc1, 15),
    'mapper2': uxrom_rom,
    'mapper3': lambda: bank_rom(3, 2, 4, cnrom, 1),
    'mapper4': lambda: bank_rom(4, 16, 4, mmc3, 15),
}
if __name__ == '__main__':
    to = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), 'roms')
    os.makedirs(to, exist_ok=True)
    for name, make in ROMS.items():
        open(os.path.join(to, name + '.nes'), 'wb').write(make())
        print(name)
