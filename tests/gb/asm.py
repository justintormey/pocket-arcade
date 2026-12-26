# A small Game Boy assembler, enough for our own test games. Two passes; one instruction, label or .db a line.
import re

R8 = ['b', 'c', 'd', 'e', 'h', 'l', '(hl)', 'a']
OPS = {}
def op(text, *code): OPS[text] = code
for i, t in enumerate('nop|ld (nn),sp|stop|jr e|jr nz,e|jr z,e|jr nc,e|jr c,e'.split('|')): op(t, i * 8)
for i, t in enumerate(['rlca', 'rrca', 'rla', 'rra', 'daa', 'cpl', 'scf', 'ccf']): op(t, 7 + i * 8)
for i, r in enumerate(['bc', 'de', 'hl', 'sp']):
    op(f'ld {r},nn', 1 + i * 16); op(f'add hl,{r}', 9 + i * 16); op(f'inc {r}', 3 + i * 16); op(f'dec {r}', 11 + i * 16)
for i, r in enumerate(['(bc)', '(de)', '(hl+)', '(hl-)']): op(f'ld {r},a', 2 + i * 16); op(f'ld a,{r}', 10 + i * 16)
for i, r in enumerate(R8):
    op(f'inc {r}', 4 + i * 8); op(f'dec {r}', 5 + i * 8); op(f'ld {r},n', 6 + i * 8)
    for j, q in enumerate(R8):
        if i != 6 or j != 6: op(f'ld {r},{q}', 0x40 + i * 8 + j)
    for j, a in enumerate(['add a,', 'adc a,', 'sub ', 'sbc a,', 'and ', 'xor ', 'or ', 'cp ']): op(a + r, 0x80 + j * 8 + i); op(a + 'n', 0xC6 + j * 8)
    for j, a in enumerate(['rlc', 'rrc', 'rl', 'rr', 'sla', 'sra', 'swap', 'srl']): op(f'{a} {r}', 0xCB, j * 8 + i)
    for j, a in enumerate(['bit', 'res', 'set']):
        for b in range(8): op(f'{a} {b},{r}', 0xCB, 0x40 + j * 64 + b * 8 + i)
op('halt', 0x76)
for i, c in enumerate(['nz', 'z', 'nc', 'c']): op(f'ret {c}', 0xC0 + i * 8); op(f'jp {c},nn', 0xC2 + i * 8); op(f'call {c},nn', 0xC4 + i * 8)
for i, r in enumerate(['bc', 'de', 'hl', 'af']): op(f'pop {r}', 0xC1 + i * 16); op(f'push {r}', 0xC5 + i * 16)
for t, c in {'jp nn': 0xC3, 'ret': 0xC9, 'call nn': 0xCD, 'reti': 0xD9, 'ldh (n),a': 0xE0, 'ld (c),a': 0xE2, 'add sp,e': 0xE8, 'jp hl': 0xE9,
             'ld (nn),a': 0xEA, 'ldh a,(n)': 0xF0, 'ld a,(c)': 0xF2, 'di': 0xF3, 'ld sp,hl': 0xF9, 'ld a,(nn)': 0xFA, 'ei': 0xFB}.items(): op(t, c)

def find(line):
    """The instruction for a line, its number type (n, nn, e or none) and the number's text."""
    if line in OPS: return OPS[line], None, None
    word, _, rest = line.partition(' ')
    args = rest.split(',')
    for i, a in enumerate(args):
        inner = a[1:-1] if a[0] == '(' else a
        for kind in ('n', 'nn', 'e'):
            t = word + ' ' + ','.join(args[:i] + [a.replace(inner, kind)] + args[i + 1:])
            if t in OPS: return OPS[t], kind, inner
    raise SyntaxError(line)

def assemble(src, at, out, names=None):
    """Put the program at address `at` of the bytearray `out`. Gives back its labels."""
    names = dict(names or {})
    lines = [re.sub(r'\s*,\s*', ',', re.sub(r'\s+', ' ', l.split(';')[0].strip())) for l in src.splitlines()]
    for last in (False, True):
        pc = at
        def val(t): return eval(t.replace('$', '0x'), {'__builtins__': {}}, names) if last else 0
        for l in filter(None, lines):
            if l.endswith(':'): names[l[:-1]] = pc; continue
            if l.startswith('.org '): pc = int(l[5:], 0); continue
            if l.startswith('.db '): code = [val(t) & 255 for t in l[4:].split(',')]
            else:
                ops, kind, text = find(l)
                code = list(ops)
                if kind == 'n': code += [val(text) & 255]
                if kind == 'nn': v = val(text) & 0xFFFF; code += [v & 255, v >> 8]
                if kind == 'e':
                    v = val(text) - pc - 2 if last else 0
                    assert -128 <= v < 128, l
                    code += [v & 255]
            if last: out[pc:pc + len(code)] = bytes(code)
            pc += len(code)
    return names

def rom(title, kind=0, banks=2, ram=0):
    """An empty game with a good header. The logo is left out but for the 4 bytes every loader looks at."""
    r = bytearray(banks * 0x4000)
    r[0x100:0x104] = b'\0\xc3\x50\x01'                      # nop, jp $150
    r[0x104:0x108] = b'\xce\xed\x66\x66'
    r[0x134:0x134 + len(title)] = title.encode()
    r[0x147], r[0x148], r[0x149] = kind, (banks // 2).bit_length() - 1, ram
    return seal(r)

def seal(r):
    s = 0
    for b in r[0x134:0x14D]: s = (s - b - 1) & 255
    r[0x14D] = s
    return r
