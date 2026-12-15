# 9x9x9 sudoku cube: every one of the 27 axis-aligned 9x9 slices is a valid sudoku.
# usage: python3 sudoku_cube.py [seed]
import random, sys

R = range(9)
rng = random.Random(sys.argv[1] if len(sys.argv) > 1 else None)

# base cube, affine over GF(3)^2: coord = 3*band + offset, digit = 3*hi + lo.
# hi = X+b+c, lo = a+Y+Z+c (x=3X+a, y=3Y+b, z=3Z+c); every line and every box in all 3 orientations hits each (hi, lo) once
base = lambda x, y, z: 3 * ((x//3 + y%3 + z%3) % 3) + (x%3 + y//3 + z%3 + z//3) % 3

# randomize with validity-preserving symmetries: shuffle bands + offsets within bands per axis, permute axes, relabel digits
perm = [[3*b + o for b in rng.sample(range(3), 3) for o in rng.sample(range(3), 3)] for _ in range(3)]
axes = rng.sample(range(3), 3)
digit = rng.sample(range(1, 10), 9)
cube = [[[digit[base(*(perm[a][(x, y, z)[a]] for a in axes))] for z in R] for y in R] for x in R]

# verify all 27 slices: rows, columns, boxes
ok = lambda g: all(sorted(s) == [*range(1, 10)] for s in [*g, *zip(*g), *([g[3*(b//3)+i][3*(b%3)+j] for i in range(3) for j in range(3)] for b in R)])
slices = [[[cube[i][j][k] for k in R] for j in R] for i in R] + [[[cube[j][i][k] for k in R] for j in R] for i in R] + [[[cube[j][k][i] for k in R] for j in R] for i in R]
if not all(map(ok, slices)): sys.exit('BUG: invalid cube')

# print layers cube[0..8], three side by side
fmt = lambda row: ' | '.join(' '.join(map(str, row[i:i+3])) for i in (0, 3, 6))
for k in (0, 3, 6):
    print('    '.join(f'layer {k+i+1}'.ljust(21) for i in range(3)))
    for r in R:
        if r in (3, 6): print('    '.join(['------+-------+------'] * 3))
        print('    '.join(fmt(cube[k+i][r]) for i in range(3)))
    print()
print('verified: all 27 slices (9 per axis) are valid sudokus')
