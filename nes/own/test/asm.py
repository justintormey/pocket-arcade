"""A small 6502 assembler, enough for the test games."""
import re
MODES = {}                                           # (name, mode) -> opcode
def add(name, **m):
    for k, v in m.items(): MODES[name, k] = v
for i, n in enumerate('ora and eor adc sta lda cmp sbc'.split()):
    b = i << 5
    add(n, izx=b | 1, zp=b | 5, ab=b | 13, izy=b | 17, zpx=b | 21, aby=b | 25, abx=b | 29)
    if n != 'sta': add(n, imm=b | 9)
for i, n in enumerate('asl rol lsr ror'.split()): add(n, zp=i << 5 | 6, acc=i << 5 | 10, ab=i << 5 | 14, zpx=i << 5 | 22, abx=i << 5 | 30)
for i, n in ((6, 'dec'), (7, 'inc')): add(n, zp=i << 5 | 6, ab=i << 5 | 14, zpx=i << 5 | 22, abx=i << 5 | 30)
add('ldx', imm=0xA2, zp=0xA6, zpy=0xB6, ab=0xAE, aby=0xBE); add('ldy', imm=0xA0, zp=0xA4, zpx=0xB4, ab=0xAC, abx=0xBC)
add('stx', zp=0x86, zpy=0x96, ab=0x8E); add('sty', zp=0x84, zpx=0x94, ab=0x8C)
add('cpx', imm=0xE0, zp=0xE4, ab=0xEC); add('cpy', imm=0xC0, zp=0xC4, ab=0xCC); add('bit', zp=0x24, ab=0x2C)
add('jmp', ab=0x4C, ind=0x6C); add('jsr', ab=0x20)
for n, o in dict(bpl=0x10, bmi=0x30, bvc=0x50, bvs=0x70, bcc=0x90, bcs=0xB0, bne=0xD0, beq=0xF0).items(): add(n, rel=o)
for n, o in dict(brk=0, php=8, clc=0x18, plp=0x28, sec=0x38, rti=0x40, pha=0x48, cli=0x58, rts=0x60, pla=0x68, sei=0x78, dey=0x88, txa=0x8A, tya=0x98,
                 txs=0x9A, tay=0xA8, tax=0xAA, clv=0xB8, tsx=0xBA, iny=0xC8, dex=0xCA, cld=0xD8, inx=0xE8, nop=0xEA, sed=0xF8).items(): add(n, imp=o)
FORMS = [(r'#(.+)', 'imm'), (r'\((.+),x\)', 'izx'), (r'\((.+)\),y', 'izy'), (r'\((.+)\)', 'ind'), (r'a', 'acc'),
         (r'<(.+),x', 'zpx'), (r'<(.+),y', 'zpy'), (r'<(.+)', 'zp'), (r'(.+),x', 'abx'), (r'(.+),y', 'aby'), (r'(.+)', 'ab')]

def assemble(src, at, out, names=None, off=0):
    """Puts the program for address `at` into the bytearray `out` at address - off. Zero page is written <name. Gives back the labels."""
    names = dict(names or {})
    names.update(lo=lambda v: v & 255, hi=lambda v: v >> 8 & 255)
    lines = [l.split(';')[0].strip() for l in src.splitlines()]
    for last in (False, True):
        pc = at
        val = lambda t: eval(t.replace('$', '0x'), {'__builtins__': {}}, names) if last else 0
        for l in filter(None, lines):
            if l.endswith(':'): names[l[:-1]] = pc; continue
            if m := re.fullmatch(r'(\w+)\s*=\s*(.+)', l): names[m[1]] = eval(m[2].replace('$', '0x'), {}, names); continue
            if l.startswith('.org '): pc = int(l[5:].replace('$', '0x'), 0); continue
            if l.startswith('.db '): code = [val(t) & 255 for t in l[4:].split(',')]
            elif l.startswith('.dw '): code = [b for t in l[4:].split(',') for b in (val(t) & 255, val(t) >> 8 & 255)]
            else:
                op, _, arg = l.partition(' ')
                arg = re.sub(r'\s+', '', arg) if "'" not in arg else arg
                if not arg: code = [MODES[op, 'imp']]
                elif (op, 'rel') in MODES:
                    v = val(arg) - pc - 2 if last else 0
                    assert -128 <= v < 128, l
                    code = [MODES[op, 'rel'], v & 255]
                else:
                    for form, mode in FORMS:
                        m = re.fullmatch(form, arg)
                        if m and (op, mode) in MODES: break
                    else: raise SyntaxError(l)
                    code = [MODES[op, mode]]
                    if mode != 'acc':
                        v = val(m[1])
                        code += [v & 255] if mode in ('imm', 'zp', 'zpx', 'zpy', 'izx', 'izy') else [v & 255, v >> 8 & 255]
            if last: out[pc - off:pc - off + len(code)] = bytes(code)
            pc += len(code)
    return names
