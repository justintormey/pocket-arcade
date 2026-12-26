# A small 6502 assembler, enough for our own test games. Two passes; one instruction, label, .org or .db a line.
# Numbers are Python expressions with $ for hex. An address under 256 written as two digits ($12) is zero page.
import re

OPS = {}
def group(names, base, step, modes):
    for i, name in enumerate(names.split()):
        for mode, code in modes.items(): OPS[name, mode] = base + i * step + code
ALU = {'(n,x)': 1, 'n': 5, '#': 9, 'nn': 13, '(n),y': 17, 'n,x': 21, 'nn,y': 25, 'nn,x': 29}
group('ora and eor adc sta lda cmp sbc', 0, 32, ALU); del OPS['sta', '#']
group('asl rol lsr ror', 0, 32, {'n': 6, 'a': 10, 'nn': 14, 'n,x': 22, 'nn,x': 30})
group('dec inc', 0xC0, 32, {'n': 6, 'nn': 14, 'n,x': 22, 'nn,x': 30})
OPS.update({('stx', 'n'): 0x86, ('stx', 'nn'): 0x8E, ('stx', 'n,y'): 0x96, ('sty', 'n'): 0x84, ('sty', 'nn'): 0x8C, ('sty', 'n,x'): 0x94,
            ('ldx', '#'): 0xA2, ('ldx', 'n'): 0xA6, ('ldx', 'nn'): 0xAE, ('ldx', 'n,y'): 0xB6, ('ldx', 'nn,y'): 0xBE,
            ('ldy', '#'): 0xA0, ('ldy', 'n'): 0xA4, ('ldy', 'nn'): 0xAC, ('ldy', 'n,x'): 0xB4, ('ldy', 'nn,x'): 0xBC,
            ('cpy', '#'): 0xC0, ('cpy', 'n'): 0xC4, ('cpy', 'nn'): 0xCC, ('cpx', '#'): 0xE0, ('cpx', 'n'): 0xE4, ('cpx', 'nn'): 0xEC,
            ('bit', 'n'): 0x24, ('bit', 'nn'): 0x2C, ('jmp', 'nn'): 0x4C, ('jmp', '(nn)'): 0x6C, ('jsr', 'nn'): 0x20})
for i, name in enumerate('bpl bmi bvc bvs bcc bcs bne beq'.split()): OPS[name, 'e'] = 0x10 + i * 32
for name, code in dict(brk=0, php=8, clc=0x18, plp=0x28, sec=0x38, rti=0x40, pha=0x48, cli=0x58, rts=0x60, pla=0x68, sei=0x78, dey=0x88, txa=0x8A,
                       tya=0x98, txs=0x9A, tay=0xA8, tax=0xAA, clv=0xB8, tsx=0xBA, iny=0xC8, dex=0xCA, cld=0xD8, inx=0xE8, nop=0xEA, sed=0xF8).items():
    OPS[name, ''] = code

def parse(line):
    """Mnemonic, mode and the number's text."""
    name, _, arg = line.partition(' ')
    if (name, 'e') in OPS: return name, 'e', arg
    if not arg or arg == 'a': return name, arg, None
    if arg[0] == '#': return name, '#', arg[1:]
    for pattern, mode in ((r'\((.*),x\)', '(n,x)'), (r'\((.*)\),y', '(n),y'), (r'\((.*)\)', '(nn)'), (r'(.*),x', 'nn,x'), (r'(.*),y', 'nn,y'), (r'(.*)', 'nn')):
        m = re.fullmatch(pattern, arg)
        if m: break
    text = m[1]
    if mode.startswith('nn') and re.fullmatch(r'\$[0-9a-f]{2}', text) and (name, mode[1:]) in OPS: mode = mode[1:]
    return name, mode, text

def assemble(src, at, names=None):
    """The program's bytes from address `at` on, and its labels."""
    names, out = dict(names or {}), bytearray()
    lines = [re.sub(r'\s*,\s*', ',', re.sub(r'\s+', ' ', l.split(';')[0].strip())) for l in src.splitlines()]
    for last in (False, True):
        pc = at
        def val(t): return int(eval(t.replace('$', '0x'), {'__builtins__': {}}, names)) if last else 0
        for l in filter(None, lines):
            if l.endswith(':'): names[l[:-1]] = pc; continue
            if l.startswith('.org '): code = bytes(int(l[5:].replace('$', '0x'), 0) - pc)
            elif l.startswith('.db '): code = bytes(val(t) & 255 for t in l[4:].split(','))
            else:
                name, mode, text = parse(l)
                code = [OPS[name, mode]]
                if mode == 'e':
                    v = val(text) - pc - 2 if last else 0
                    assert -128 <= v < 128, l
                    code.append(v & 255)
                elif 'nn' in mode: v = val(text) & 0xFFFF; code += [v & 255, v >> 8]
                elif text is not None: v = val(text); assert -128 <= v < 256, l; code.append(v & 255)
            if last: out += bytes(code)
            pc += len(code)
    return out, names

def ines(mapper, prg, chr=b'', vertical=False, battery=False):
    assert len(prg) % 0x4000 == 0 and len(chr) % 0x2000 == 0
    flags = (mapper & 15) << 4 | vertical | battery << 1
    return bytes([*b'NES\x1a', len(prg) >> 14, len(chr) >> 13, flags, mapper & 0xF0]) + bytes(8) + bytes(prg) + bytes(chr)
