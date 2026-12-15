# VM assembler + vm_data packer. usage: python3 asm.py chall.asm vm_data
# syntax: `label:`, `.code` / `.data` sections, `.byte`/`.word` lists, `.ascii "str"`, `.rand N` (random filler),
# registers r0-r15, immediates (dec/hex/'c'/label, +/- terms), memory operands [rB+disp], `;` comments
import ast, random, re, struct, sys

# mnemonic -> (opcode, operand format); must match itab[] in chall.c
OPS = {'nop': (0x13, 'n'), 'halt': (0x60, 'n'), 'ret': (0xD6, 'n'), 'mov': (0x38, 'rr'), 'add': (0xF3, 'rr'),
       'sub': (0xAC, 'rr'), 'and': (0x86, 'rr'), 'or': (0x5D, 'rr'), 'xor': (0xE3, 'rr'), 'shl': (0xED, 'rr'),
       'shr': (0x62, 'rr'), 'cmp': (0x51, 'rr'), 'not': (0x80, 'r'), 'push': (0xDE, 'r'), 'pop': (0x3B, 'r'),
       'read': (0x5C, 'r'), 'write': (0xC2, 'r'), 'movi': (0x22, 'ri'), 'addi': (0xC1, 'ri'), 'subi': (0xEF, 'ri'),
       'andi': (0x05, 'ri'), 'ori': (0xC0, 'ri'), 'xori': (0xE1, 'ri'), 'cmpi': (0x36, 'ri'), 'shli': (0x83, 'rs'),
       'shri': (0xDD, 'rs'), 'ldb': (0x34, 'm'), 'ldw': (0x49, 'm'), 'stb': (0xAD, 'm'), 'stw': (0x2B, 'm'),
       'jmp': (0xF6, 'j'), 'jz': (0x14, 'j'), 'jnz': (0x1D, 'j'), 'jc': (0x8B, 'j'), 'jnc': (0xB2, 'j'),
       'jn': (0xCB, 'j'), 'jnn': (0x7E, 'j'), 'call': (0x07, 'j'), 'sys': (0xC6, 's')}
SIZE = {'n': 1, 'r': 2, 'rr': 2, 'ri': 4, 'rs': 3, 'm': 4, 'j': 3, 's': 2}
NARGS = {'n': 0, 'r': 1, 'rr': 2, 'ri': 2, 'rs': 2, 'm': 2, 'j': 1, 's': 1}
rng = random.Random(0xEBA52765)
sym = {}

def val(e, lo, hi):
    v, terms = 0, re.findall(r'([+-]?)\s*([^\s+-]+)', e)
    if not terms: raise ValueError('missing operand')
    for sign, t in terms:
        if re.fullmatch(r'[A-Za-z_]\w*', t) and t not in sym: raise ValueError(f'undefined symbol {t!r}')
        x = sym[t] if t in sym else ord(ast.literal_eval(t)) if t[0] == "'" else int(t, 0)
        v += -x if sign == '-' else x
    if not lo <= v <= hi: raise ValueError(f'{e!r} out of range')
    return v

def reg(s):
    m = re.fullmatch(r'r(\d+)', s.strip().lower())
    if not m or int(m[1]) > 15: raise ValueError(f'bad register {s!r}')
    return int(m[1])

def size(op, rest):
    if op in OPS: return SIZE[OPS[op][1]]
    if op in ('.byte', '.word'): return len(rest.split(',') if rest else []) * (1 if op == '.byte' else 2)
    if op == '.ascii': return len(ast.literal_eval(rest))
    if op == '.rand': return int(rest, 0)
    raise ValueError(f'unknown op {op!r}')

def encode(op, rest, pc):
    args = [a.strip() for a in rest.split(',')] if rest else []
    if op == '.byte': return bytes(val(a, -0x80, 0xFF) & 0xFF for a in args)
    if op == '.word': return b''.join(struct.pack('<H', val(a, -0x8000, 0xFFFF) & 0xFFFF) for a in args)
    if op == '.ascii': return ast.literal_eval(rest).encode('latin-1')
    if op == '.rand': return bytes(rng.randrange(256) for _ in range(int(rest, 0)))
    opc, f = OPS[op]
    if len(args) != NARGS[f]: raise ValueError(f'{op} takes {NARGS[f]} operands')
    imm16 = lambda e: struct.pack('<H', val(e, -0x8000, 0xFFFF) & 0xFFFF)
    if f == 'n': return bytes([opc])
    if f == 'r': return bytes([opc, reg(args[0])])
    if f == 'rr': return bytes([opc, reg(args[0]) << 4 | reg(args[1])])
    if f == 'ri': return bytes([opc, reg(args[0])]) + imm16(args[1])
    if f == 'rs': return bytes([opc, reg(args[0]), val(args[1], 0, 15)])
    if f == 'j': return bytes([opc]) + struct.pack('<h', val(args[0], 0, 0xFFFF) - (pc + 3))
    if f == 's': return bytes([opc, val(args[0], 0, 3)])
    m = re.fullmatch(r'\[\s*(r\d+)\s*([+-].*)?\]', args[1], re.I)
    if not m: raise ValueError(f'bad memory operand {args[1]!r}')
    return bytes([opc, reg(args[0]) << 4 | reg(m[1])]) + imm16(m[2] or '0')

# parse into (line, label, op, rest)
src = []
for no, line in enumerate(open(sys.argv[1]), 1):
    line = re.sub(r'("(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\')|;.*', lambda m: m[1] or '', line).strip()
    if m := re.match(r'(\w+):\s*(.*)', line):
        src.append((no, m[1], None, None))
        line = m[2]
    if m := re.match(r'(\S+)\s*(.*)', line): src.append((no, None, m[1].lower(), m[2]))

# two passes: label addresses per section, then encoding with resolved branches
for final in (False, True):
    out, sec = {'.code': bytearray(), '.data': bytearray()}, '.code'
    for no, label, op, rest in src:
        try:
            if label:
                if not final and label in sym: raise ValueError(f'duplicate label {label!r}')
                sym[label] = len(out[sec])
            elif op in out: sec = op
            else: out[sec] += encode(op, rest, len(out[sec])) if final else bytes(size(op, rest))
        except Exception as e: sys.exit(f'{sys.argv[1]}:{no}: {e}')
code, data = out['.code'], out['.data']
if len(code) > 0x1000 or len(data) > 0x800: sys.exit('image too large')

# image = u16 code length, u16 data length, code, data, random padding to whole pages
img = struct.pack('<HH', len(code), len(data)) + code + data
img += bytes(rng.randrange(256) for _ in range(-len(img) % 64))

# custom twister (MT19937 layout, altered constants)
def mt(x):
    s = [x]
    for i in range(1, 624): s.append((0x798E3A35 * (s[-1] ^ s[-1] >> 30) + i) & 0xFFFFFFFF)
    while True:
        for i in range(624):
            y = s[i] & 0x80000000 | s[(i + 1) % 624] & 0x7FFFFFFF
            s[i] = s[(i + 397) % 624] ^ y >> 1 ^ (0xA428C44A if y & 1 else 0)
        for y in s:
            y ^= y >> 11; y ^= y << 7 & 0x91C03700; y ^= y << 15 & 0x57D60000
            yield y ^ y >> 18

# per page: key + shuffle from a twister seeded by the master stream; chain, add, rotate, xor, shuffle
block = lambda m: struct.pack('<16I', *(next(m) for _ in range(16)))
g = mt(0x2CF50A29)
prev, enc = block(g), bytearray()
for p in range(0, len(img), 64):
    k = mt(next(g))
    key, perm = block(k), list(range(64))
    for j in range(63, 0, -1):
        r = next(k) % (j + 1)
        perm[j], perm[r] = perm[r], perm[j]
    c = bytearray(64)
    for j in range(64):
        r, v = key[j] >> 3 & 7, (img[p + j] ^ prev[j]) + key[j] & 0xFF
        c[perm[j]] = (v << r | v >> (8 - r)) & 0xFF ^ key[(j * 7 + 3) & 63]
    enc += c
    prev = c
open(sys.argv[2], 'wb').write(enc)
print(f'code {len(code)} B, data {len(data)} B, {len(enc) // 64} pages')
