# reference solver: decrypt vm_data, unmask the givens, solve the cube, print the digits for the blanks
# usage: python3 solve.py | ./chall
import struct, sys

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

# pages
raw = open('vm_data', 'rb').read()
block = lambda m: struct.pack('<16I', *(next(m) for _ in range(16)))
g = mt(0x2CF50A29)
prev, img = block(g), bytearray()
for p in range(0, len(raw), 64):
    k = mt(next(g))
    key, perm = block(k), list(range(64))
    for j in range(63, 0, -1):
        r = next(k) % (j + 1)
        perm[j], perm[r] = perm[r], perm[j]
    c = raw[p:p + 64]
    for j in range(64):
        v, r = c[perm[j]] ^ key[(j * 7 + 3) & 63], key[j] >> 3 & 7
        img.append(((v >> r | v << (8 - r)) & 0xFF) - key[j] & 0xFF ^ prev[j])
    prev = c

# data segment: label(6) path(7) seed(2) enc[729]; givens = enc ^ low byte of xorshift16 stream
cl, dl = struct.unpack_from('<HH', img)
d = img[4 + cl:4 + cl + dl]
s, cube = struct.unpack_from('<H', d, 13)[0], []
for b in d[15:15 + 729]:
    s ^= s << 7 & 0xFFFF; s ^= s >> 9; s ^= s << 8 & 0xFFFF
    cube.append(b ^ s & 0xFF)
blanks = [i for i in range(729) if not cube[i]]

# constraints: lines along each axis + 3x3 boxes of every slice
R = range(9)
at = lambda x, y, z: 81 * x + 9 * y + z
sq = [[(3 * bi + i, 3 * bj + j) for i in range(3) for j in range(3)] for bi in range(3) for bj in range(3)]
groups = [[f(a, b, k) for k in R] for a in R for b in R for f in (at, lambda a, b, k: at(a, k, b), lambda a, b, k: at(k, a, b))]
groups += [[f(n, p, q) for p, q in cells] for n in R for cells in sq for f in (at, lambda n, p, q: at(p, n, q), lambda n, p, q: at(p, q, n))]
peers = [set() for _ in range(729)]
for grp in groups:
    for i in grp: peers[i].update(grp)

def solve():  # backtracking on the most constrained blank
    best = None
    for i in range(729):
        if cube[i]: continue
        opts = set(range(1, 10)) - {cube[p] for p in peers[i]}
        if best is None or len(opts) < len(best[1]): best = (i, opts)
        if not opts: return False
    if best is None: return True
    for v in best[1]:
        cube[best[0]] = v
        if solve(): return True
    cube[best[0]] = 0
    return False

sys.setrecursionlimit(5000)
if not solve(): sys.exit('no solution')
print(''.join(str(cube[i]) for i in blanks))
