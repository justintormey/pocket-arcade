# Builds the test games. Our own code, no copied parts. See the notes beside each one. Usage: make_roms.py [folder]
import os, sys
from asm import assemble, rom

# Shared start: screen off, stack, clear RAM and maps, load the tiles, plain palettes.
# Tiles: 0 empty, 1 full, 2 checks, 3 ball, 4 brick, 5 stripe, 16-31 the hex digits.
START = '''
  di
  ld sp,$DFFF
wait0: ldh a,($44)
  cp 145
  jr nz,wait0
  xor a
  ldh ($40),a
  ld hl,$C000
clr1: ld (hl),0
  inc hl
  ld a,h
  cp $D0
  jr nz,clr1
  ld hl,$FE00
clr2: ld (hl),0
  inc l
  ld a,l
  cp $A0
  jr nz,clr2
  ld hl,$9800
clr3: ld (hl),0
  inc hl
  ld a,h
  cp $A0
  jr nz,clr3
  ld hl,tiles
  ld de,$8000
  ld bc,512
copy: ld a,(hl+)
  ld (de),a
  inc de
  dec bc
  ld a,b
  or c
  jr nz,copy
  ld a,$E4
  ldh ($47),a
  ldh ($48),a
  ld a,$1B
  ldh ($49),a
  ld hl,dma            ; sprites are copied by a small routine in HRAM
  ld c,$80
hram: ld a,(hl+)
  ld (c),a
  inc c
  ld a,c
  cp $8A
  jr nz,hram
  jp main
dma: ld a,$C1
  ldh ($46),a
  ld a,40
dmaw: dec a
  jr nz,dmaw
  ret
'''.replace(': ', ':\n')
# held buttons into b: down up left right start select b a
PAD = '''
pad:
  ld a,$20
  ldh ($00),a
  ldh a,($00)
  ldh a,($00)
  cpl
  and $0F
  swap a
  ld b,a
  ld a,$10
  ldh ($00),a
  ldh a,($00)
  ldh a,($00)
  cpl
  and $0F
  or b
  ld b,a
  ld a,$30
  ldh ($00),a
  ret
; a as two hex digits at hl
hex:
  push af
  swap a
  and $0F
  or $10
  ld (hl+),a
  pop af
  and $0F
  or $10
  ld (hl+),a
  ret
; wait for the picture to end, with interrupts doing the waiting
vsync:
  halt
  nop
  ld a,($C000)
  or a
  jr z,vsync
  xor a
  ld ($C000),a
  ret
vblank:
  push af
  ld a,1
  ld ($C000),a
  pop af
  reti
'''
DIGITS = ['0E11131519110E', '040C040404040E', '0E11010204081F', '1F02040201110E', '02060A121F0202', '1F101E0101110E', '0608101E11110E', '1F010204080808',
          '0E11110E11110E', '0E11110F01020C', '0E11111F111111', '1E11111E11111E', '0E11101010110E', '1C12111111121C', '1F10101E10101F', '1F10101E101010']

def tiles():
    t = bytearray(512)
    def put(n, rows): t[n * 16:n * 16 + 16] = bytes(b for lo, hi in rows for b in (lo, hi))
    put(1, [(255, 255)] * 8)
    put(2, [(0xF0, 0)] * 4 + [(0x0F, 0)] * 4)
    ball = [0x3C, 0x7E, 0xFF, 0xFF, 0xFF, 0xFF, 0x7E, 0x3C]
    put(3, [(b, b & ~(0x30 if 1 < i < 4 else 0)) for i, b in enumerate(ball)])
    put(4, [(0xFF, 0), (0x01, 0xFE), (0x01, 0xFE), (0xFF, 0), (0xFF, 0), (0x10, 0xEF), (0x10, 0xEF), (0xFF, 0)])
    put(5, [(0xAA, 0x55)] * 8)
    for i, d in enumerate(DIGITS): put(16 + i, [(b << 2, b << 2) for b in bytes.fromhex(d)] + [(0, 0)])
    return bytes(t)

def game(name, src, title, vec=(), **kw):
    r = rom(title, **kw)
    n = assemble(START + PAD + src + '\ntiles:\n', 0x150, r)
    r[n['tiles']:n['tiles'] + 512] = tiles()
    for at, to in vec: r[at:at + 3] = bytes([0xC3, n[to] & 255, n[to] >> 8])
    out[name] = r
    return n

out = {}
VB = (0x40, 'vblank')

# scroll: ground sliding by, a ball moved by the pad, a window that shows the held buttons, one dark tile each in the
# order down up left right start select b a. A changes the ball's colours. Below line 72 the ground slides twice as fast.
# RAM: C001 x, C002 y, C003 slide, C004 held buttons, C005 frames.
game('scroll.gb', '''
main:
  ld hl,$9800
  ld c,0
fill:
  ld a,l
  swap a
  rlca
  xor l
  and 3
  jr nz,fill2
  ld a,2
  jr fill3
fill2:
  ld a,4
fill3:
  bit 1,h
  ld (hl+),a
  ld a,h
  cp $9C
  jr nz,fill
  ld a,80
  ld ($C001),a
  ld ($C002),a
  ld a,72
  ldh ($45),a
  ld a,$40
  ldh ($41),a
  ld a,128
  ldh ($4A),a
  ld a,7
  ldh ($4B),a
  ld a,3
  ldh ($FF),a
  ld a,$F3            ; screen, window map 2, window, tiles at 8000, sprites, ground
  ldh ($40),a
  ei
loop:
  call vsync
  call $FF80
  ld hl,$C003
  inc (hl)
  ld a,(hl)
  ldh ($43),a
  ld hl,$C005
  inc (hl)
  call pad
  ld a,b
  ld ($C004),a
  ld hl,$9C00
  ld c,8
  ld d,b
show:
  xor a
  rl d
  adc a,0
  ld (hl+),a
  dec c
  jr nz,show
  ld hl,$C001
  bit 4,b
  jr z,no1
  inc (hl)
no1:
  bit 5,b
  jr z,no2
  dec (hl)
no2:
  inc l
  bit 6,b
  jr z,no3
  dec (hl)
no3:
  bit 7,b
  jr z,no4
  inc (hl)
no4:
  ld a,(hl)
  ld ($C100),a
  ld a,($C001)
  ld ($C101),a
  ld a,3
  ld ($C102),a
  xor a
  bit 0,b
  jr z,no5
  ld a,$10
no5:
  ld ($C103),a
  jp loop
line:
  push af
  ld a,($C003)
  add a,a
  ldh ($43),a
  pop af
  reti
''', 'SCROLL', [VB, (0x48, 'line')])

# heavy: never rests. 40 balls, ten to a line in four bands, a ground of busy tiles, a fast timer interrupt,
# and arithmetic and copying in between. C010 counts rounds of work, C011 timer ticks.
n = game('heavy.gb', '''
main:
  ld hl,$9800
fill:
  ld a,l
  and 1
  add a,4
  ld (hl+),a
  ld a,h
  cp $9C
  jr nz,fill
  ld hl,$C100
  ld b,40
  ld c,0
place:
  ld a,c              ; y: 40 + 24 * (n / 10)
  push bc
  ld b,40
band:
  cp 10
  jr c,band2
  sub 10
  push af
  ld a,b
  add a,24
  ld b,a
  pop af
  jr band
band2:
  ld d,a
  ld a,b
  ld (hl+),a
  ld a,d              ; x: 16 * column + 12
  swap a
  add a,12
  ld (hl+),a
  ld a,3
  ld (hl+),a
  ld a,c
  and 1
  swap a
  ld (hl+),a
  pop bc
  inc c
  dec b
  jr nz,place
  ld a,$F0
  ldh ($06),a
  ld a,5
  ldh ($07),a
  ld a,5
  ldh ($FF),a
  ld a,$93
  ldh ($40),a
  ei
work:                 ; copy, add, shift
  ld hl,$C200
  ld de,$C300
  ld b,128
w1:
  ld a,(hl+)
  add a,b
  rlca
  xor e
  ld (de),a
  inc e
  dec b
  jr nz,w1
  ld hl,$C300
  ld de,$C200
  ld b,128
w2:
  ld a,(hl+)
  ld (de),a
  inc e
  srl a
  adc a,c
  ld c,a
  dec b
  jr nz,w2
  ld hl,$C010
  inc (hl)
  ld a,($C000)
  or a
  jr z,work
  xor a
  ld ($C000),a
  ldh ($42),a
  ld hl,$C101         ; every ball one step right
  ld b,40
  ld de,4
w3:
  inc (hl)
  ld a,(hl)
  cp 168
  jr c,w4
  ld (hl),0
w4:
  add hl,de
  dec b
  jr nz,w3
  jp work
frame:
  push af
  call $FF80
  ldh a,($43)
  inc a
  ldh ($43),a
  ld a,1
  ld ($C000),a
  pop af
  reti
tick:
  push hl
  ld hl,$C011
  inc (hl)
  pop hl
  reti
''', 'HEAVY', [(0x40, 'frame'), (0x50, 'tick')])

# banks: every ROM bank holds its own number and a routine that gives it back. The game asks all of them over and over:
# line 1 right answers, line 2 wrong ones, line 3 rounds. C020 right, C021 wrong, C022 rounds.
# banks.gb is a 1 MB cartridge of kind 1 (this kind can not reach bank 20 hex, so 3E right), banks5.gb is kind 5.
def banks(name, kind, count, pick):
    n = game(name, f'''
main:
  ld a,1
  ldh ($FF),a
  ld a,$91
  ldh ($40),a
  ei
round:
  xor a
  ld ($C020),a
  ld ($C021),a
  ld d,1              ; bank
next:
  {pick}
  ld a,($4000)
  cp d
  jr nz,wrong
  call $4001
  cp d
  jr nz,wrong
  ld hl,$C020
  inc (hl)
  jr after
wrong:
  ld hl,$C021
  inc (hl)
after:
  inc d
  ld a,d
  and $1F
  jr nz,after2
  {'inc d' if kind == 1 else 'nop'}
after2:
  ld a,d
  cp {count}
  jr c,next
  ld hl,$C022
  inc (hl)
  call vsync
  ld a,($C020)
  ld hl,$9821
  call hex
  ld a,($C021)
  ld hl,$9861
  call hex
  ld a,($C022)
  ld hl,$98A1
  call hex
  jp round
''', 'BANKS' + str(kind), [VB], kind=kind, banks=count)
    for b in range(1, count):
        out[name][b * 0x4000:b * 0x4000 + 4] = bytes([b, 0x3E, b, 0xC9])       # number, ld a,number, ret
banks('banks.gb', 1, 64, 'ld a,d\nld ($2000),a\nswap a\nrrca\nand 3\nld ($4000),a')
banks('banks5.gb', 0x19, 8, 'ld a,d\nld ($2000),a')

# save: a number kept in the cartridge. A adds one, B takes one away, so it must be there next time. The first time ever it
# starts at 0. A second line shows 55 when each RAM bank still holds what was put there. C030 number, C031 check.
# save.gb: kind 1, one 8 KB bank. save32.gb: kind 5, four banks. save2.gb: kind 2, its 512 half bytes.
def saver(name, kind, ram, count):
    game(name, f'''
main:
  ld a,$0A
  ld ($0000),a
  ld a,($A001)        ; marked before?
  and $0F
  cp $05
  jr z,known
  ld a,5
  ld ($A001),a
  xor a
  ld ($A000),a
  ld ($A002),a
  ld b,{count - 1}
mark:
  ld a,b
  or a
  jr z,known
  ld ($4000),a
  ld ($A123),a
  dec b
  jr mark
known:
  ld b,{count - 1}
  ld c,$55
check:
  ld a,b
  or a
  jr z,checked
  ld ($4000),a
  ld a,($A123)
  cp b
  jr z,same
  ld c,$EE
same:
  dec b
  jr check
checked:
  xor a
  ld ($4000),a
  ld a,c
  ld ($C031),a
  ld a,1
  ldh ($FF),a
  ld a,$91
  ldh ($40),a
  ei
loop:
  call vsync
  ld a,($C030)
  ld hl,$9821
  call hex
  ld a,($C031)
  ld hl,$9861
  call hex
  call pad
  ld a,($C032)        ; buttons that just went down
  cpl
  and b
  ld c,a
  ld a,b
  ld ($C032),a
  ld a,($A002)        ; two half bytes, so kind 2 can keep them
  and $0F
  swap a
  ld d,a
  ld a,($A000)
  and $0F
  or d
  bit 0,c
  jr z,no1
  inc a
no1:
  bit 1,c
  jr z,no2
  dec a
no2:
  ld ($C030),a
  ld ($A000),a
  swap a
  ld ($A002),a
  jp loop
''', name[:-3].upper(), [VB], kind=kind, ram=ram)
saver('save.gb', 3, 2, 1)
saver('save32.gb', 0x1B, 3, 4)
saver('save2.gb', 6, 0, 1)

# crash: runs one second, then hits an instruction that does not exist.
game('crash.gb', '''
main:
  ld a,1
  ldh ($FF),a
  ld a,$91
  ldh ($40),a
  ei
  ld b,60
loop:
  call vsync
  dec b
  jr nz,loop
  .db $D3
''', 'CRASH', [VB])

# sleep: halts with every interrupt off, so nothing can ever wake it.
game('sleep.gb', '''
main:
  ld a,$91
  ldh ($40),a
  xor a
  ldh ($FF),a
forever:
  halt
  nop
  ld hl,$C040
  inc (hl)
  jr forever
''', 'SLEEP')

folder = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.abspath(__file__)) + '/roms'
os.makedirs(folder, exist_ok=True)
for name, r in out.items():
    open(os.path.join(folder, name), 'wb').write(r)
    print(name, len(r))
