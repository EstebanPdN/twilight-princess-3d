#!/usr/bin/env python3
"""What the console's colour combiners make of the programs the game sends.

    tev_probe.py make OUT.bin --banks DIR     the cells: checks, every kind of
                                              stage, the programs of the banks
    tev_probe.py read OUT.bin LOG             what each cell should be against
                                              what the console drew

The diagnostic build draws one 8x8 square a cell when tev-probe.txt is among
its options and sdmc:/3ds/forge.test/tev-probe.bin is on the card
(runtime/tev_probe.hpp), and writes the colours to its log ("DLTEV"). A cell is
36 words: five registers of each of the six stages, the buffer's update flags,
its colour, the vertex colour and one texel for each unit (RGBA, red in the
lowest byte, as the registers have it).
"""
import argparse, collections, glob, itertools, os, random, re, struct
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

CELL = struct.Struct('<36I'); MAGIC = 0x56455444; BATCH = 512
# native_material_pack.py's enumerations as the PICA has them.
SOURCES = [0, 3, 4, 5, 14, 15, 13]
RGB_OPS = [0, 1, 2, 3, 4, 5, 8, 9, 12, 13]
FUNCTIONS = [0, 1, 2, 3, 4, 5, 6, 8, 9]
PRI, T0, T1, T2, BUF, CON, PREV = 0, 3, 4, 5, 13, 14, 15
NAMES = {0: 'primary', 3: 'tex0', 4: 'tex1', 5: 'tex2', 13: 'buffer', 14: 'constant', 15: 'previous'}
OPS = {0: '.c', 1: '.1-c', 2: '.a', 3: '.1-a', 4: '.r', 5: '.1-r', 8: '.g', 9: '.1-g', 12: '.b', 13: '.1-b'}
AOPS = ['.a', '.1-a', '.r', '.1-r', '.g', '.1-g', '.b', '.1-b']
FN = ['replace', 'modulate', 'add', 'addSigned', 'lerp', 'subtract', 'dot3', 'dot3a', 'multiplyAdd', 'addMultiply']


def arity(f): return 1 if f == 0 else 3 if f in (4, 8, 9) else 2


def stage(rgb=(PREV, 0, 0), rop=(0, 0, 0), fn=0, alpha=(PREV, 0, 0), aop=(0, 0, 0), afn=0, scale=0, ascale=0, constant=0xffffffff):
    return (rgb[0] | rgb[1] << 4 | rgb[2] << 8 | alpha[0] << 16 | alpha[1] << 20 | alpha[2] << 24,
            rop[0] | rop[1] << 4 | rop[2] << 8 | aop[0] << 12 | aop[1] << 16 | aop[2] << 20,
            fn | afn << 16, constant, scale | ascale << 16)


def rgba(v): return [(v >> 8*k & 255)/255 for k in range(4)]


def run(cell, replace_operand=None):
    """The colour a cell should leave: the PICA's combiners as documented.
    replace_operand(stage, lane, operand, value, sources): another reading of one."""
    words = cell[:30]; update, colour = cell[30], cell[31]
    fixed = {PRI: rgba(cell[32]), T0: rgba(cell[33]), T1: rgba(cell[34]), T2: rgba(cell[35])}
    previous = [0.]*4; buffer = [0.]*4; following = rgba(colour)
    for n in range(6):
        s, o, f, k, z = words[5*n:5*n+5]
        have = dict(fixed); have[CON] = rgba(k); have[PREV] = previous; have[BUF] = buffer; have[1] = have[2] = [0, 0, 0, 1]; have[6] = [0]*4
        colours = []
        for j in range(3):
            v = have[s >> 4*j & 15]; op = o >> 4*j & 15
            c = v[:3] if op < 2 else [v[{1: 3, 2: 0, 4: 1, 6: 2}[op >> 1]]]*3
            if op & 1: c = [1-x for x in c]
            if replace_operand: c = replace_operand(n, 'rgb', j, c, have, (s, o, f, k, z))
            colours.append(c)
        alphas = []
        for j in range(3):
            v = have[s >> 16+4*j & 15]; op = o >> 12+4*j & 7
            c = v[{0: 3, 1: 0, 2: 1, 3: 2}[op >> 1]]
            alphas.append(1-c if op & 1 else c)
        def combine(fn, a, b, c):
            if fn == 0: return a
            if fn == 1: return a*b
            if fn == 2: return a+b
            if fn == 3: return a+b-.5
            if fn == 4: return a*c+b*(1-c)
            if fn == 5: return a-b
            if fn == 8: return a*b+c
            if fn == 9: return min(a+b, 1)*c
            if fn == 6: return float('nan')  # no such sum of one number: not judged
            raise ValueError(fn)
        fn, afn = f & 15, f >> 16 & 15
        if fn in (6, 7):
            d = sum(4*(a-.5)*(b-.5) for a, b in zip(colours[0], colours[1])); out = [d]*3
        else: out = [combine(fn, *x) for x in zip(*colours)]
        out = [min(max(min(max(x, 0), 1)*(1 << (z & 3)), 0), 1) for x in out]
        a = min(max(min(max(combine(afn, *alphas), 0), 1)*(1 << (z >> 16 & 3)), 0), 1)
        previous = out+[a]
        buffer = list(following)
        if n < 4:
            if update >> 8+n & 1: following[:3] = previous[:3]
            if update >> 12+n & 1: following[3] = previous[3]
    return previous


def name(cell):
    out = []
    for n in range(6):
        s, o, f, k, z = cell[5*n:5*n+5]
        if (s & 15, o & 15, f, s >> 16 & 15, o >> 12 & 7, z) == (PREV, 0, 0, PREV, 0, 0): continue
        rgb = ', '.join(NAMES.get(s >> 4*j & 15, '?')+OPS.get(o >> 4*j & 15, '?') for j in range(arity(f & 15)))
        al = ', '.join(NAMES.get(s >> 16+4*j & 15, '?')+AOPS[o >> 12+4*j & 7] for j in range(arity(f >> 16 & 15)))
        out.append(f'{n}: {FN[f & 15]}({rgb}) x{1 << (z & 3)} | {FN[f >> 16 & 15]}({al})')
    return '; '.join(out)+f'; buffer {cell[30] >> 8 & 255:02x}'


def bank_programs(path):
    """Stage lists of one bank: records of 32 bytes behind a head of 32 (native_material_pack.py)."""
    d = Path(path).read_bytes(); found = set()
    for a in range(0, len(d)-64, 4):
        n = d[a]
        if not 1 <= n <= 6 or d[a+1] > 7 or d[a+2] > 4 or d[a+3] > 3 or d[a+26:a+32] != bytes(6): continue
        rows = []
        for k in range(n):
            c = d[a+32+32*k:a+64+32*k]
            if len(c) < 32 or max(c[:6]) > 6 or max(c[6:9]) > 9 or max(c[9:12]) > 7 or c[12] > 8 or c[13] > 8 or c[14] > 2 or c[15] > 2 or max(c[20:24]) > 68 or c[24:32] != bytes(8): break
            rows.append(tuple(c[:16]))
        else: found.add((tuple(rows), d[a+8] & 15, d[a+9] & 15, d[a+1]))
    return found


def convert(row):
    r = [SOURCES[x] for x in row[:3]]; a = [SOURCES[x] for x in row[3:6]]
    return dict(rgb=r, alpha=a, rop=[RGB_OPS[x] for x in row[6:9]], aop=list(row[9:12]), fn=FUNCTIONS[row[12]], afn=FUNCTIONS[row[13]], scale=row[14], ascale=row[15])


def make(a):
    rng = random.Random(1222)
    colour = lambda alpha=None: rng.randrange(1 << 24) | (rng.randrange(256) if alpha is None else alpha) << 24
    keep = stage()
    def cell(stages, update=0, opaque=0, buffer=None):
        stages = list(stages)+[keep]*(6-len(stages))
        return tuple(x for s in stages for x in s)+(update << 8, colour() if buffer is None else buffer, colour(),
                     colour(255 if opaque & 1 else None), colour(255 if opaque & 2 else None), colour(255 if opaque & 4 else None))
    checks = [cell([stage((s, 0, 0), alpha=(s, 0, 0), constant=colour())]) for s in (PRI, T0, T1, T2)]*4
    kinds = []
    # One stage of each kind at each place, its neighbours known: what the
    # third operand gets, with and without the buffer taking a stage's colour.
    lanes = [((PREV, 0, 0), 0), ((CON, PREV, 0), 1), ((PRI, T2, 0), 1)]
    for at, fn, place, op, pair, buffers, lane in itertools.product(range(6), (4, 8, 9, 1), range(3), (2, 3), ((T2, T1), (T0, T1), (CON, PREV), (PREV, CON), (T1, CON)), range(3), lanes):
        if place >= arity(fn): continue
        others = list(pair); sources = others[:place]+[PRI]+others[place:]; ops = [0]*3; ops[place] = op
        if at == 0 and PREV in sources: continue
        before = [stage((T0, CON, 0), fn=2, alpha=(PRI, T2, 0), afn=1, constant=colour())]+[stage((PREV, T0, 0), fn=1, constant=colour())]*(at-1) if at else []
        update = 0 if not buffers else 1 << min(max(at-2+buffers, 0), 3)
        al = lane if at or PREV not in lane[0] else ((CON, PRI, 0), 1)
        kinds.append(cell(before+[stage(tuple(sources), tuple(ops), fn, al[0], (0, 0, 0), al[1], constant=colour())], update, opaque=7))
    programs = set()
    if a.banks:
        with ProcessPoolExecutor(a.jobs) as pool:
            for found in pool.map(bank_programs, sorted(glob.glob(str(a.banks)+'/*.dna')), chunksize=16): programs |= found
    real = []
    for rows, rgb, al, mask in sorted(programs):
        rows = [convert(r) for r in rows]
        def build(more=()):
            return [stage(r['rgb'], r['rop'], r['fn'], r['alpha'], r['aop'], r['afn'], r['scale'], r['ascale'], colour()) for r in rows]+list(more)
        reads = {(r[lane][j], r[ops][j]) for r in rows for lane, ops, fn in (('rgb', 'rop', 'fn'), ('alpha', 'aop', 'afn')) for j in range(arity(r[fn]))}
        first = {x for x, _ in reads if x == PREV} and rows[0]
        if first and any(rows[0][lane][j] == PREV for lane, fn in (('rgb', 'fn'), ('alpha', 'afn')) for j in range(arity(rows[0][fn]))): continue
        update = rgb | al << 4
        real += [cell(build(), update, opaque=rng.choice((7, 0))) for _ in range(2)]
        if len(rows) < 6:
            factor = (T2, 0) if not mask & 4 else (PRI, 2) if (PRI, 2) not in reads and (PRI, 3) not in reads and (PRI, 0) not in {(r['alpha'][j], r['aop'][j]) for r in rows for j in range(arity(r['afn']))} else None
            if factor: real.append(cell(build([stage((CON, PREV, factor[0]), (0, 0, factor[1]), 4, constant=colour())]), update, opaque=rng.choice((7, 0))))
    cells = kinds+real; batches = []
    for at in range(0, len(cells), BATCH-len(checks)): batches.append(checks+cells[at:at+BATCH-len(checks)])
    while len(batches[-1]) < BATCH: batches[-1].append(checks[0])
    flat = [c for b in batches for c in b]
    a.output.write_bytes(struct.pack('<4I', MAGIC, len(flat), len(checks), len(kinds))+b''.join(CELL.pack(*c) for c in flat))
    print(f'{len(flat)} cells in {len(batches)} pictures: {len(kinds)} kinds of stage, {len(real)} of {len(programs)} programs; {a.output.stat().st_size} bytes')


def load(path):
    d = path.read_bytes(); magic, count, checks, kinds = struct.unpack_from('<4I', d)
    if magic != MAGIC or len(d) != 16+count*CELL.size: raise ValueError('Not a list of cells')
    return [CELL.unpack_from(d, 16+n*CELL.size) for n in range(count)], checks, kinds


def results(log, count):
    got = {}
    for line in log.read_text(errors='replace').splitlines():
        m = re.search(r'DLTEV (\d+)((?: [0-9a-f]{8})+)', line)
        if m:
            for k, w in enumerate(m[2].split()): got[int(m[1])+k] = int(w, 16)
    if len(got) != count: raise ValueError(f'{len(got)} of {count} cells in the log')
    return [got[n] for n in range(count)]


def read(a):
    cells, checks, kinds = load(a.cells); got = results(a.log, len(cells))
    out = lambda w: [(w >> s & 255)/255 for s in (24, 16, 8, 0)]
    # The picture's rows and the texels' rows, from the cells that only copy one input.
    best = []
    for flip in (0, 1):
        place = lambda n: (n//BATCH)*BATCH+((31-(n % BATCH)//16) if flip else (n % BATCH)//16)*16+n % 16
        error = sum(max(abs(x-y) for x, y in zip(run(cells[n]), out(got[place(n)]))) for b in range(0, len(cells), BATCH) for n in range(b, b+checks))
        best.append((error, flip, place))
    error, flip, place = min(best, key=lambda x: x[:2])
    print(f'checks: mean error {error/(len(cells)//BATCH*checks)*255:.1f} of 255 (rows {"from the bottom" if flip else "from the top"})')
    wrong = []
    for n, c in enumerate(cells):
        if n % BATCH < checks: continue
        want, have = run(c), out(got[place(n)])
        rgb = max(abs(x-y) for x, y in zip(want[:3], have[:3]))*255; al = abs(want[3]-have[3])*255
        if rgb > a.tolerance or al > a.tolerance: wrong.append((n, rgb, al, c, want, have))
    print(f'{len(wrong)} of {len(cells)} cells differ by more than {a.tolerance}')
    groups = collections.defaultdict(list)
    for n, rgb, al, c, want, have in wrong: groups[re.sub(r' x\d', '', name(c))].append((n, rgb, al, want, have))
    for k, v in sorted(groups.items(), key=lambda x: -len(x[1]))[:a.show]:
        n, rgb, al, want, have = v[0]
        print(f'{len(v):4d}  {k}\n        cell {n}: colour off by {rgb:.0f}, alpha by {al:.0f}; should be {[round(x*255) for x in want]}, is {[round(x*255) for x in have]}')


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); sub = p.add_subparsers(required=True)
    m = sub.add_parser('make'); m.add_argument('output', type=Path); m.add_argument('--banks', type=Path); m.add_argument('--jobs', type=int, default=6); m.set_defaults(call=make)
    r = sub.add_parser('read'); r.add_argument('cells', type=Path); r.add_argument('log', type=Path); r.add_argument('--tolerance', type=float, default=12); r.add_argument('--show', type=int, default=60); r.set_defaults(call=read)
    a = p.parse_args(); a.call(a)


if __name__ == '__main__': main()
