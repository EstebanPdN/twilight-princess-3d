#!/usr/bin/env python3
"""data_twilight.py on a made-up disc: the file read back with other code than
the writer's, what a later run makes again, damaged files and disc images,
runs cut short.

Works in a copy of the converter's tree, so that it can change a module.
Needs what the tool needs: clang++, libctru, tex3ds's rg_etc1 and lz4."""
import fcntl
import hashlib
import json
import os
from pathlib import Path
import random
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
import data_twilight
from j3d_native_geometry import sections
from list_stage_spawns import rarc_files, yaz0
from test_native_mesh_levels import model as skeleton
from test_native_model_plan import fixture, rebuild

BLOCK = 128 << 10
DISC_BYTES = b'SVR3' + b'\xff' * 8  # what the disc's models have where the tag goes


def u16(data, at):
    return struct.unpack_from('>H', data, at)[0]


def u32(data, at):
    return struct.unpack_from('>I', data, at)[0]


# ---- The disc ---------------------------------------------------------------
def model(seed, images, bends=False):
    """The model of test_native_model_plan.py with a TEX1 in the disc's order:
    headers, pictures, names. images: the two names; a name that starts with *
    has its pictures somewhere else. bends: the material has an indirect stage."""
    blocks = sections(fixture())
    old, noise = blocks['TEX1'], random.Random(seed)
    headers, pictures, rows, text = bytearray(), bytearray(), bytearray(), bytearray()
    for n, name in enumerate(images):
        header = bytearray(old[u32(old, 12) + 32 * n:][:32])
        struct.pack_into('>I', header, 28, 0 if name[0] == '*' else 32 * (len(images) - n) + len(pictures))
        headers += header
        if name[0] != '*':
            pictures += noise.randbytes(160)  # CMPR, 16 x 16 and 8 x 8
        rows += struct.pack('>2H', 0, 4 + 4 * len(images) + len(text))
        text += name.strip('*').encode() + b'\0'
    names_at = 32 + len(headers) + len(pictures)
    block = struct.pack('>4sI2H2I', b'TEX1', 0, len(images), 0xffff, 32, names_at).ljust(32, b'\0') + headers + pictures
    block = bytearray(block + struct.pack('>2H', len(images), 0xffff) + rows + text)
    blocks['TEX1'] = block
    if bends:
        blocks['MAT3'] = material = bytearray(blocks['MAT3'])
        struct.pack_into('>I', material, 24, len(material))
        material += b'\1' + bytes(311)
    for block in blocks.values():
        if isinstance(block, bytearray):
            block += bytes(-len(block) % 32)
            struct.pack_into('>I', block, 4, len(block))
    made = bytearray(rebuild([bytes(block) for block in blocks.values()]))
    made[0x10:0x1c] = DISC_BYTES
    return bytes(made)


def field(seed, images):
    """The model above with a skeleton that can be read and, for its two squares, 576
    over a low hill and one beside them: from afar fewer triangles show the same."""
    blocks = {name: bytearray(block) for name, block in sections(model(seed, images)).items()}
    still = (1, 1, 1), (0, 0, 0), (0, 0, 0)
    blocks['JNT1'] = sections(skeleton([(None, *still), (0, *still), (1, *still)], [(False, 0)]))['JNT1']
    vertices, shape, side = blocks['VTX1'], blocks['SHP1'], 25
    struct.pack_into('>I', vertices, 12, len(vertices))
    vertices += b''.join(struct.pack('>3h', 40 * x, x * (side - 1 - x) * y * (side - 1 - y) // 200, 40 * y) for y in range(side) for x in range(side))
    vertices += struct.pack('>12h', *(x for corner in ((1100, 0), (1140, 0), (1100, 40), (1140, 40)) for x in (corner[0], 0, corner[1])))
    lists = [[[row * side + x + side * low for x in range(side) for low in range(2)] for row in range(side - 1)], [range(side ** 2, side ** 2 + 4)]]
    shape += bytes(-len(shape) % 32)
    struct.pack_into('>I', shape, 32, len(shape))
    draws = []
    for strips in lists:
        data = b''.join(struct.pack('>BH', 0x98, len(strip)) + b''.join(struct.pack('>BH4x2f', 0, at, 0, 0) for at in strip) for strip in strips)
        data += bytes(-len(data) % 32)
        draws += len(data), sum(draws[::2])
        shape += data
    struct.pack_into('>4I', shape, u32(shape, 40), *draws)
    for block in vertices, shape:
        block += bytes(-len(block) % 32)
        struct.pack_into('>I', block, 4, len(block))
    made = bytearray(rebuild([bytes(block) for block in blocks.values()]))
    made[0x10:0x1c] = DISC_BYTES
    return bytes(made)


def image(kind, width, height, seed):
    """A .bti: IA8 (3) or CMPR (14)."""
    data = random.Random(seed).randbytes(width * height * {3: 16, 14: 4}[kind] // 8)
    return struct.pack('>2B2H14x2B2xB3xI', kind, 2 if kind == 3 else 0, width, height, 1, 1, 1, 32) + data


def packed(data):
    """Yaz0 of single bytes."""
    return struct.pack('>4sI8x', b'Yaz0', len(data)) + b''.join(b'\xff' + data[at:at + 8] for at in range(0, len(data), 8))


def archive(files):
    """A RARC with one folder."""
    text, rows, data = bytearray(b'.\0..\0made\0'), bytearray(), bytearray()
    for number, (name, contents) in enumerate(files.items()):
        rows += struct.pack('>2H4I', number, 0, 0x11 << 24 | len(text), len(data), len(contents), 0)
        text += name.encode() + b'\0'
        data += contents
        data += bytes(-len(data) % 32)
    for name, folder in (0, 0), (2, 0xffffffff):
        rows += struct.pack('>2H4I', 0xffff, 0, 2 << 24 | name, folder, 16, 0)
    count = len(files) + 2
    rows += bytes(-len(rows) % 32)
    text += bytes(-len(text) % 32)
    data_at = 64 + len(rows) + len(text)
    return (struct.pack('>4s5I8x', b'RARC', 32 + data_at + len(data), 32, data_at, len(data), len(data)) +
            struct.pack('>6IHB5x', 1, 32, count, 64, len(text), 64 + len(rows), count, 1) +
            struct.pack('>4sI2HI16x', b'ROOT', 5, 0, count, 0) + rows + text + data)


def disc(files):
    """A disc image of `files` with what the tools look at (the game's name, an
    empty program, the file table), and each file's row in the table."""
    folders = {}
    for path, contents in files.items():
        *way, name = path[1:].split('/')
        at = folders
        for folder in way:
            at = at.setdefault(folder, {})
        at[name] = contents
    start, table_at = 0x4000, 0x1000
    rows, names, data, places = [None], bytearray(), bytearray(), {}

    def add(folder, path, parent):
        for name, contents in folder.items():
            row, text = len(rows), len(names)
            rows.append(None)
            names.extend(name.encode() + b'\0')
            if isinstance(contents, dict):
                add(contents, f'{path}/{name}', row)
                rows[row] = 1 << 24 | text, parent, len(rows)
            else:
                rows[row] = text, start + len(data), len(contents)
                places[f'{path}/{name}'] = row
                data.extend(contents + bytes(-len(contents) % 32))
    add(folders, '', 0)
    rows[0] = 1 << 24, 0, len(rows)
    table = b''.join(struct.pack('>3I', *row) for row in rows) + names
    head = bytearray(start)
    head[:6], head[0x1c:0x20] = b'GZ2E01', bytes.fromhex('c2339f3d')
    struct.pack_into('>3I', head, 0x420, 0x440, table_at, len(table))
    head[table_at:table_at + len(table)] = table
    assert len(head) == start
    return bytes(head + data), places


def grass():
    """d_a_grass.rel as compile_native_foliage.py reads it: a triangle in each list."""
    program = bytearray(0xc000)
    for at in 0x8b00, 0x8be0, 0x8cc0, 0x9d20, 0x9e80, 0xb7c0, 0xb900, 0xb9e0:
        program[at:at + 15] = bytes((0x98, 0, 3, 0, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0))
    return bytes(program)


# What the file leaves out of each model: its pictures, all but its eye, or nothing.
LEFT_OUT = {'coat.bmd': 'all', 'alone.bmd': 'all', 'room.bmd': 'all', 'face.bmd': 'not the eye', 'bend.bmd': '', 'taker.bmd': '', 'giver.bmd': '',
            'inner.bmd': '', 'odd.bmd': '', 'field.bmd': 'all'}


def made_files():
    noise, coat = random.Random(5), model(1, ['made_coat', 'made_lining'])
    sound = noise.randbytes(BLOCK + 1000)
    odd = bytearray(model(9, ['made_coat', 'made_lining']))
    odd[odd.index(b'TEX1') + 32] = 7  # no such format: no ready model
    return {
        '/Audiores/made.ast': sound,
        '/Audiores/same.ast': sound,
        '/RELS.arc': archive({'d_a_grass.rel': packed(grass())}),
        '/map/made.map': b'symbols' * 40,
        '/opening.bnr': b'',
        '/res/Msgus/made.bin': noise.randbytes(150000) + b'the same words ' * 20000,
        '/res/Object/Alone.arc': archive({'made.txt': b'text', 'alone.bmd': packed(model(2, ['made_coat', 'made_lining'])), 'coat.bmd': coat}),
        # Noise does not compress: the block is stored plain and the test can edit the tag in it.
        '/res/Object/Bend.arc': archive({'bend.bmd': model(3, ['made_coat', 'made_lining'], bends=True), 'noise.bin': noise.randbytes(100000)}),
        '/res/Object/Coat.arc': packed(archive({'coat.bmd': coat})),
        '/res/Object/Face.arc': packed(archive({'face.bmd': model(4, ['made_eye', 'made_coat'])})),
        '/res/Object/Field.arc': packed(archive({'field.bmd': field(10, ['made_coat', 'made_lining'])})),
        # What the taker bends is the giver's picture (mDoExt_setupShareTexture).
        '/res/Object/Lend.arc': archive({'taker.bmd': model(5, ['made_coat', '*made_lent'], bends=True), 'giver.bmd': model(6, ['made_lent', 'made_lining'])}),
        '/res/Object/Nest.arc': archive({'inner.arc': archive({'inner.bmd': model(7, ['made_coat', 'made_lining'])})}),
        '/res/Object/Odd.arc': archive({'odd.bmd': bytes(odd)}),
        '/res/Stage/F_MADE/R00_00.arc': packed(archive({'room.bmd': model(8, ['made_coat', '*made_wall'])})),
        '/res/Stage/F_MADE/STG_00.arc': packed(archive({**{f'cloudtx_0{n}.bti': image(3, 64, 32, n) for n in (1, 2, 3)}, 'made_wall.bti': image(14, 16, 16, 4)})),
    }


# ---- The file, read without the writer's code -------------------------------
def lz4(data, size):
    out, at = bytearray(), 0

    def whole(count):
        nonlocal at
        more = 255 if count == 15 else 0
        while more == 255:
            more = data[at]
            count += more
            at += 1
        return count
    while True:
        token = data[at]
        at += 1
        count = whole(token >> 4)
        out += data[at:at + count]
        at += count
        if at == len(data):
            break
        distance = data[at] | data[at + 1] << 8
        at += 2
        for _ in range(whole(token & 15) + 4):
            out.append(out[-distance])
    assert len(out) == size
    return out


def sum_of(data):
    a, c = len(data), 0
    for word, in struct.iter_unpack('<I', data + bytes(-len(data) % 4)):
        a = a + word & 0xffffffff
        c = c + a & 0xffffffff
    return a ^ (c << 16 | c >> 16) & 0xffffffff


class File:
    def __init__(self, path):
        self.data = data = path.read_bytes()
        magic, version, self.cooked, size, self.at, count, total, block, zero = struct.unpack_from('<8s8I', data)
        self.index = data[self.at:self.at + count]
        assert (magic, version, size, self.at, block, zero) == (b'DUSKDATA', 2, len(data), 512, BLOCK, 0)
        assert u32(data[508:512][::-1], 0) == sum_of(data[:508]) and total == sum_of(self.index) and not any(data[128:508])
        self.tables = [struct.unpack_from('<2I', data, 40 + 8 * n) for n in range(6)] + [struct.unpack_from('<2I', data, 120)]
        self.entries, self.blocks, self.models, self.variants, names, self.sums = (
            [row for row in struct.iter_unpack(form, self.index[at:at + rows * struct.calcsize(form)])]
            for form, (at, rows) in zip(('<4I', '<2I', '<32s2I', '<3I', '<24sI', '<I'), self.tables[:2] + self.tables[3:]))
        self.banks = {name.rstrip(b'\0').decode(): self.entry(row) for name, row in names}
        # Sound has a sum for each 128 KiB, entry by entry.
        assert self.sums == [(sum_of(data[at + n:at + min(n + BLOCK, count)]),)
                             for at, count, _, first in self.entries if first == 0xffffffff for n in range(0, count, BLOCK)]

    def entry(self, number):
        at, size, stored, first = self.entries[number]
        if first == 0xffffffff:  # sound: as it is, from a sector on
            assert stored == size and at % 512 == 0
            return self.data[at:at + size]
        out, begin = bytearray(), at
        while len(out) < size:
            length, total = self.blocks[first]
            part = self.data[at:at + (length & 0x7fffffff)]
            assert total == sum_of(part)
            out += part if length >> 31 else lz4(part, min(BLOCK, size - len(out)))
            at += len(part) + 3 & ~3
            first += 1
        assert at == begin + stored
        return bytes(out)

    def edited(self, number, at, new):
        """The file with other bytes in the first block of an entry, and every sum right."""
        begin, _, _, first = self.entries[number]
        length = self.blocks[first][0]
        assert length >> 31, 'the block is not stored plain'
        data = bytearray(self.data)
        data[begin + at:begin + at + len(new)] = new
        struct.pack_into('<I', data, self.at + self.tables[1][0] + 8 * first + 4, sum_of(data[begin:begin + (length & 0x7fffffff)]))
        return self.sealed(data)

    def sealed(self, data):
        struct.pack_into('<I', data, 28, sum_of(data[self.at:self.at + len(self.index)]))
        struct.pack_into('<I', data, 508, sum_of(data[:508]))
        return data


def compare(file, files, places, iso, keep_texels=False):
    """Every disc file of `file` is the disc's, but for what the format says."""
    assert file.data[88:120] == iso[:32]
    at, size = u32(iso, 0x424), u32(iso, 0x428)
    disc_table, (first, count) = iso[at:at + size], file.tables[2]
    table = bytearray(file.index[first:first + count])
    numbers = {row[0]: number for number, row in enumerate(file.models)}
    assert list(numbers) == sorted(numbers)
    seen = set()

    def models(got, right):
        got, right = dict(rarc_files(got)), dict(rarc_files(right))
        assert list(got) == list(right)
        for name in right:
            mine, original = yaz0(got[name]), yaz0(right[name])
            if original[:4] == b'RARC':
                models(mine, original)
                continue
            wanted = bytearray(original)
            if original[:4] == b'J3D2':
                sha = hashlib.sha256(original).digest()
                assert file.models[numbers[sha]][1] == len(original)
                wanted[0x10:0x1c] = b'DLID' + struct.pack('>I', numbers[sha]) + sha[:4]
                block = original.index(b'TEX1')
                begin, end = block + 96, block + u32(original, block + 16)
                begin += 128 * (LEFT_OUT[name] == 'not the eye')  # the first level, which a face keeps
                assert any(original[begin:end])
                if LEFT_OUT[name] and not keep_texels:
                    wanted[begin:end] = bytes(end - begin)
                seen.add(name)
            assert mine == wanted, name
    for path, contents in files.items():
        row, right = places[path], yaz0(contents) if path.endswith('.arc') else contents
        got = file.entry(row)
        assert (u32(table, row * 12 + 4), u32(table, row * 12 + 8)) == (row, len(got)), path
        table[row * 12 + 4:row * 12 + 12] = disc_table[row * 12 + 4:row * 12 + 12]
        if path.endswith('.map'):
            assert not got
        elif path.endswith('.arc'):
            assert len(got) == len(right), path
            models(got, right)
        else:
            assert got == right, path
    assert table == disc_table and seen == set(LEFT_OUT)
    return numbers


# ---- The command ------------------------------------------------------------
class Tool:
    def __init__(self, folder, iso):
        self.tree, self.work, self.output, self.iso = folder / 'tree', folder / 'work', folder / 'data.twilight', iso
        for part in 'Tools/3ds', 'Source/platforms/3ds':
            shutil.copytree(ROOT / part, self.tree / part, ignore=shutil.ignore_patterns('__pycache__'))
        for name in 'src/d/actor/d_grass.inc', 'src/d/actor/d_flower.inc', 'extern/aurora/include/dolphin/ppc_math.h':  # the last one for lines.hpp
            (self.tree / 'Source' / name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(ROOT / 'Source' / name, self.tree / 'Source' / name)

    def command(self, *more, jobs=3):
        return [sys.executable, '-I', self.tree / 'Tools/3ds/data_twilight.py', '--iso', self.iso, '--any-contents', '--output', self.output,
                '--work', self.work, '--jobs', str(jobs), *more]

    def receipts(self):
        return {path.stem.replace('~', '/'): path.stat().st_mtime_ns for path in (self.work / 'receipts').glob('*.json')}

    def made(self, *more, **how):
        """Runs the command; the steps it made."""
        before = self.receipts()
        done = subprocess.run(self.command(*more, **how), capture_output=True, text=True)
        assert not done.returncode, done.stdout + done.stderr
        assert not self.halves()
        return {step for step, date in self.receipts().items() if before.get(step) != date}

    def makes(self, wanted, *more):
        """Runs the command, which has to make these steps and no others."""
        made = self.made(*more)
        assert made == wanted, (made - wanted, wanted - made)

    def refused(self, *more):
        done = subprocess.run(self.command(*more), capture_output=True, text=True)
        assert done.returncode == 1 and 'leaked' not in done.stderr, done.stdout + done.stderr
        return done.stderr

    def halves(self):
        return [path for path in self.output.parent.glob('*.part')]

    def receipt(self, step):
        return json.loads((self.work / 'receipts' / (step.replace('/', '~') + '.json')).read_text())

    def reads(self, step):
        return json.loads((self.work / 'reads' / (self.receipt(step)['read'] + '.json')).read_text())

    def check(self, data, plan=None):
        """What the checking program says of `data` as the file."""
        path, lines = self.output.with_name('damaged'), self.output.with_name('plan')
        path.write_bytes(data)
        lines.write_text(plan or (self.work / 'plan.txt').read_text())
        done = subprocess.run([self.work / 'tools/data_twilight', 'check', lines, path, '2'], capture_output=True, text=True)
        path.unlink()
        return done.stderr.strip() if done.returncode else ''

    def killed(self, number):
        """A run of one process at a time, stopped by `number` once it has done an archive."""
        run = subprocess.Popen(self.command(jobs=1), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        while not any((self.work / 'receipts').glob('archive*.json')):
            assert run.poll() is None, run.stdout.read()
            time.sleep(.01)
        os.kill(run.pid, number)
        said, _ = run.communicate(timeout=60)  # until no step of the run is left to write there
        assert run.returncode == (1 if 'data_twilight.py: interrupted' in said else -signal.SIGKILL), said
        assert not self.output.exists() and not self.halves()


def disc_images(folder, iso):
    """What the command says of an image that is not the game's disc or not whole, before it makes anything."""
    path = folder / 'game.iso'

    def said(image, any_contents=False):
        path.write_bytes(image)
        try:
            files, _ = data_twilight.open_disc(path, any_contents)
        except SystemExit as why:
            return str(why)
        assert len(files) == len(made_files())
        return ''

    def changed(at, new):
        return iso[:at] + new + iso[at + len(new):]
    for first, kind in (b'RVZ\1', 'an RVZ file'), (b'\1\xc0\x0b\xb1', 'a GCZ file'), (b'PK\3\4', 'a ZIP file'):
        assert kind in said(changed(0, first), True)
    assert 'is a Wii disc' in said(changed(0x18, bytes.fromhex('5d1c9ea3')), True)
    assert 'not the image of a GameCube disc' in said(b'', True) and 'not the image of a GameCube disc' in said(changed(0x1c, bytes(4)), True)
    assert 'another disc, Some Game (GSOM01)' in said(b'GSOM01' + changed(0x20, b'Some Game\0')[6:], True)
    assert 'revision 1 of the game' in said(changed(7, b'\1'), True)
    table = u32(iso, 0x424)
    folders = [table + 12 * row for row in range(1, u32(iso, table + 8)) if iso[table + 12 * row]]
    for damage in changed(folders[0] + 8, bytes(4)), changed(folders[0] + 8, b'\xff' * 4), changed(table + 8, b'\xff' * 4), iso[:table + 4]:
        assert 'its file table cannot be read' in said(damage, True)
    # Names that would make lines of their own in the plan, or paths out of their folder.
    name = iso.index(b'STG_00.arc\0', table)
    for wrong in b'\n', b'\t', b'\r', b'/', b'\\', b'\x7f', b'\x1b', b'\0', b'..\0':
        assert 'its file table cannot be read' in said(changed(name, wrong), True), wrong
    last = max(data_twilight.read_fst(path.open('rb')).items(), key=lambda file: file[1]) if path.write_bytes(iso) else None
    assert f'is cut short: 1 of its {len(made_files())} files are not whole or not there, the first {last[0]}.' in said(iso[:last[1][0] + last[1][1] - 1], True)

    # The disc itself: as it is, or with other bytes between its files; not with one bit of a file wrong.
    known = dict(data_twilight.ORIGINAL)
    assert 'damaged or was changed' in said(iso) and not said(iso, True)
    with path.open('rb') as disc:
        files = data_twilight.read_fst(disc)
        data_twilight.ORIGINAL['GZ2E01'] = hashlib.sha256(iso).hexdigest(), data_twilight.disc_contents(disc, iso[:0x440], files)
    at, count = files['/res/Object/Face.arc']
    assert not said(iso) and iso[at + count] == 0 and not said(changed(at + count, b'\7'))
    assert 'damaged or was changed' in said(changed(at + count - 1, bytes((iso[at + count - 1] ^ 4,))))
    data_twilight.ORIGINAL.update(known)


def two_runs(folder):
    """Two runs with a work folder each and the same output. The second writes while
    the first checks its file: each file that gets the name is one run's own, whole."""
    stand_in = """#!{python}
import pathlib, sys, time
mode, name = sys.argv[1], pathlib.Path(sys.argv[3])
mine, folder = pathlib.Path(sys.argv[0]).parents[1].name, pathlib.Path({folder!r})
def wait(what):
    for _ in range(4000):
        if (folder / what).exists(): return
        time.sleep(.005)
    sys.exit('it waited in vain until ' + what)
if mode == 'check':
    with name.open() as written:
        (folder / (mine + ' checks')).touch()
        if mine == 'first': wait('second writes')
        sys.exit(written.read() != mine + ', all of it')
if mine == 'second': wait('first checks')
with name.open('w') as out:
    out.write(mine)
    out.flush()
    (folder / (mine + ' writes')).touch()
    if mine == 'second': wait('first is done')
    out.write(', all of it')
"""
    output, runs = folder / 'data.twilight', []
    for name in 'first', 'second':
        program = folder / name / 'tools/data_twilight'
        program.parent.mkdir(parents=True)
        program.write_text(stand_in.format(python=sys.executable, folder=str(folder)))
        program.chmod(0o755)
        runs.append(subprocess.Popen([sys.executable, '-c', f'import data_twilight_steps as s, pathlib; s.WORK, s.JOBS = pathlib.Path({str(folder / name)!r}), 1; '
                                      f's.file("plan", {str(output)!r}, "")'], cwd=ROOT / 'Tools/3ds'))
    assert runs[0].wait(60) == 0 and output.read_text() == 'first, all of it'
    (folder / 'first is done').touch()
    assert runs[1].wait(60) == 0 and output.read_text() == 'second, all of it'
    assert not list(folder.glob('*.part'))


# The archives whose models' lists of fewer triangles are looked for; the coat's with the first one that has it.
LISTS = {f'levels/res/{name}.arc' for name in ('Object/Alone', 'Object/Bend', 'Object/Face', 'Object/Field', 'Object/Lend', 'Stage/F_MADE/R00_00')}


def lists_of_the_hill(tool):
    """The only model with lists (the others' skeletons cannot be read): its bank has them after all it had, and its ready model has each run."""
    assert [sorted(row.get('skipped', 'read') for row in tool.receipt(step)['result'].values()) for step in sorted(LISTS)] == \
        [['Source joint table offsets'] * n if n else ['read'] for n in (2, 1, 1, 0, 2, 1)]
    hill, = (tool.work / 'levels').iterdir()
    pack, bare = hill.read_bytes(), (tool.work / 'banks' / hill.name).read_bytes()
    at, size = struct.unpack_from('<2I', pack, 116)
    section = pack[at:at + size]
    assert at == len(bare) and pack[128:at] == bare[128:] and section[:8] == b'DUSKLV01'
    ready = (tool.work / 'models' / (hill.stem + '.gpu')).read_bytes()
    runs = [struct.unpack_from('<2I', section, 32 + 20 * n + 12) for n in range(struct.unpack_from('<I', section, 16)[0])]
    assert runs and all(ready.count(section[start:start + count]) == 1 for start, count in runs)
    return hill


def finished_banks(tool, files, first):
    """--banks: conversions made with the converter's own command, one archive and then all of them."""
    one, report = tool.work.with_name('one'), tool.work.with_name('one.json')
    # Another converter, so another bank for the same model: its pictures stand on their head.
    module, line = tool.tree / 'Tools/3ds/j3d_native_textures.py', "        if compact and fmt=='rgba8' and 'barrier' not in metadata:"
    source = module.read_text()
    assert source.count(line) == 1
    module.write_text(source.replace(line, '        payload=payload[::-1]\n' + line))
    subprocess.run([sys.executable, tool.tree / 'Tools/3ds/compile_native_assets.py', '--iso', tool.iso, '--archive', '/res/Object/Bend.arc',
                    '--output', one, '--report', report], check=True, capture_output=True)
    module.write_text(source)
    bank, = one.glob('*.dna')
    assert bank.read_bytes() != (tool.work / 'banks' / bank.name).read_bytes()
    tool.makes({'levels/res/Object/Bend.arc', 'models', 'file'}, '--banks', one, report)
    other = File(tool.output)
    differ = [mine[0].hex() for mine, before in zip(other.models, first.models)
              if mine[2] != 0xffffffff and any(other.entry(mine[2] + n) != first.entry(before[2] + n) for n in range(2))]
    assert differ == [bank.stem] and len(other.models) == len(first.models)
    tool.makes({'levels/res/Object/Bend.arc', 'models', 'file'})  # and what was converted here is still there
    assert tool.output.read_bytes() == first.data

    # A folder and reports that are not one whole conversion, or not for this disc or game.
    told = json.loads(report.read_text())
    row, = told['models']

    def said(rows, *more):
        report.write_text(json.dumps(dict(told, models=rows)))
        return tool.refused('--banks', one, report, *more)
    assert 'name its reports too' in tool.refused('--banks', one)
    assert 'is not a report of compile_native_assets.py' in tool.refused('--banks', one, tool.iso)
    assert 'this one has no /res/Object/Foreign.arc' in said([dict(row, archive='/res/Object/Foreign.arc')])
    assert '1 of the 1 banks in' in said([])
    whole = bank.read_bytes()
    bank.write_bytes(whole[:-1] + bytes((whole[-1] ^ 1,)))
    assert 'is not the bank that its report tells of, /res/Object/Bend.arc/bend.bmd' in said([row])
    bank.write_bytes(whole[:8] + struct.pack('<I', 99) + whole[12:])
    assert 'models: SystemExit: 1 of 8 banks are not for the game of this tree' in said([dict(row, native_sha256=hashlib.sha256(bank.read_bytes()).hexdigest())])
    bank.unlink()
    assert 'lacks 1 of the 1 banks its reports name, the first of /res/Object/Bend.arc/bend.bmd' in said([row])
    tool.makes({'levels/res/Object/Bend.arc', 'models'})
    assert tool.output.read_bytes() == first.data

    # All of them: nothing is converted, and the file is the same.
    full, reports = tool.work.with_name('full'), [tool.work.with_name(f'full-{n}.json') for n in range(2)]
    shutil.copytree(tool.work / 'banks', full)
    rows = json.loads((tool.work / 'report.json').read_text())['models']
    for n, path in enumerate(reports):
        path.write_text(json.dumps(dict(models=[row for row in rows if (row['archive'] < '/res/Object/D') == bool(n)])))
    for path in [*(tool.work / 'banks').iterdir(), *(tool.work / 'receipts').glob('archive*'), tool.output]:
        path.unlink()
    unnamed = {'archive' + path for path in files if path.endswith('.arc')} - {'archive' + row['archive'] for row in rows}
    tool.makes({'file', *unnamed}, '--banks', full, *reports)  # those have no model to convert
    assert tool.output.read_bytes() == first.data


def main():
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder).resolve()
        files = made_files()
        iso, places = disc(files)
        disc_images(folder, iso)
        (folder / 'runs').mkdir()
        two_runs(folder / 'runs')
        (folder / 'made.iso').write_bytes(iso)
        tool = Tool(folder, folder / 'made.iso')
        archives = {'archive' + path for path in files if path.endswith('.arc')}

        # The whole command, and all of what it wrote.
        made = tool.made()
        inspected = {step for step in made if step.startswith('inspect')}
        assert made - inspected == {'converters', 'writer', 'looks', 'images', 'clouds', 'grass', *archives, *LISTS, 'models', 'file'}
        # Every archive with a bank: not the odd one, nor the one whose model lies in an archive of its own, where the converter does not look.
        assert sorted(name for step in inspected for name in tool.receipt(step)['given']['arguments'][0]) == \
            ['/res/Object/' + name + '.arc' for name in ('Alone', 'Bend', 'Coat', 'Face', 'Field', 'Lend')] + ['/res/Stage/F_MADE/R00_00.arc']
        first = File(tool.output)
        numbers = compare(first, files, places, iso)
        ready = [bytes(sha) for sha, _, entry in first.models if entry != 0xffffffff]
        cooked = {bytes.fromhex(path.stem): path for path in (tool.work / 'models').glob('*.cpu')}
        # coat, alone, face, bend, field and giver; the room's with its stage's wall; the taker's with what the giver lends.
        assert len(ready) == 8 and set(ready) == set(cooked) and len(first.models) == len(LEFT_OUT) + 2
        for sha, path in cooked.items():
            entry = first.models[numbers[sha]][2]
            assert (first.entry(entry), first.entry(entry + 1)) == (path.read_bytes(), path.with_suffix('.gpu').read_bytes())
        hill = lists_of_the_hill(tool)
        assert first.entries[places['/Audiores/made.ast']] == first.entries[places['/Audiores/same.ast']]
        room = hashlib.sha256(dict(rarc_files(yaz0(files['/res/Stage/F_MADE/R00_00.arc'])))['room.bmd']).digest()
        (base, stage, result), = first.variants
        assert (base, stage) == (numbers[room], places['/res/Stage/F_MADE/STG_00.arc']) and first.models[result][2] != 0xffffffff
        assert set(first.banks) == {'images.dni', 'clouds.dnt', 'grass.dnp', 'grass.dnt'}
        assert all((tool.work / 'small' / name).read_bytes() == data for name, data in first.banks.items())

        # A step knows its headers, and the module that would be read if it were there.
        reads = tool.reads('writer')
        header = 'Source/platforms/3ds/native/face_source.hpp'
        assert reads['tree:' + header] == hashlib.sha256((ROOT / header).read_bytes()).hexdigest()
        assert tool.reads('clouds')['tree:Tools/3ds/struct.py'] is None

        # Nothing new, nothing made.
        kept = tool.output.stat()
        tool.makes(set())
        assert tool.output.stat().st_ino == kept.st_ino and tool.output.stat().st_mtime_ns == kept.st_mtime_ns
        assert tool.check(first.data) == ''

        # One module: its step and the file, and only its bank differs.
        module = tool.tree / 'Tools/3ds/compile_native_clouds.py'
        source = module.read_text()
        module.write_text(source.replace('enumerate(shared, 1)', 'enumerate(shared[::-1], 1)'))
        assert module.read_text() != source and tool.made() == {'clouds', 'file'}
        other = File(tool.output)
        assert {name for name in first.banks if first.banks[name] != other.banks[name]} == {'clouds.dnt'}
        assert compare(other, files, places, iso) == numbers
        module.write_text(source)
        tool.makes({'clouds', 'file'})
        assert tool.output.read_bytes() == first.data
        module.write_text(source + '# The same bank: the file stays.\n')
        tool.makes({'clouds'})

        # Another renderer: every bank is read back with it and made ready again, none is converted.
        module = tool.tree / 'Source/platforms/3ds/native/renderer.cpp'
        source = module.read_text()
        module.write_text(source + '\nnamespace dusk::pica { extern const char made[]; const char made[] = "another renderer"; }\n')
        tool.makes({'converters', *inspected, 'models'})
        assert tool.output.read_bytes() == first.data
        module.write_text(source)
        tool.makes({'converters', *inspected, 'models'})

        # The module that makes the lists: they are made again, the banks are not, and the same ones are no reason for more.
        module = tool.tree / 'Tools/3ds/native_mesh_levels.py'
        module.write_text(module.read_text() + '# The same lists.\n')
        tool.makes({'converters', *LISTS})

        # A damaged or lost result is made again, and a bank that nothing wrote goes.
        bend = next(path for path in (tool.work / 'banks').glob('*.dna') if path.stem == hashlib.sha256(
            dict(rarc_files(files['/res/Object/Bend.arc']))['bend.bmd']).hexdigest())
        bank = bytearray(bend.read_bytes())
        bank[len(bank) // 2] ^= 1
        bend.write_bytes(bank)
        hill.write_bytes(hill.read_bytes()[:-1])
        next((tool.work / 'models').glob('*.gpu')).unlink()
        strays = [path.with_name('00' * 32 + '.dna') for path in (bend, hill)]
        for stray in strays:
            stray.write_bytes(b'stray')
        tool.output.write_bytes(first.data[:-1])
        tool.makes({'archive/res/Object/Bend.arc', 'levels/res/Object/Field.arc', 'models', 'file'})
        assert not any(stray.exists() for stray in strays)
        assert tool.output.read_bytes() == first.data

        # With the pictures: the file alone, and only they differ.
        tool.makes({'file'}, '--keep-texels')
        compare(File(tool.output), files, places, iso, keep_texels=True)
        tool.makes({'file'})
        assert tool.output.read_bytes() == first.data

        # The checking program sees any byte that is not right, wherever it is.
        row = places['/res/Object/Bend.arc']
        inside = first.entry(row).index(b'J3D2bmd3') + 0x10
        tag = first.entry(row)[inside:inside + 12]
        assert tag[:4] == b'DLID' and first.edited(row, inside, tag) == first.data
        for wrong in tag[:4] + struct.pack('>I', u32(tag, 4) ^ 1) + tag[8:], tag[:11] + bytes((tag[11] ^ 1,)), DISC_BYTES:
            assert f'contents of entry {row} ' in tool.check(first.edited(row, inside, wrong))
        for at in 9, 100, 600, first.entries[row][0] + 5, len(first.data) - 1:
            damaged = bytearray(first.data)
            damaged[at] ^= 16
            assert tool.check(damaged), at
        assert tool.check(first.data[:-4])
        # A sum of the sound too, which the game looks at only after an error of the card.
        song = places['/Audiores/same.ast']
        damaged = bytearray(first.data)
        damaged[first.at + first.tables[6][0] + 4 * sum(-(-count // BLOCK) for _, count, _, at in first.entries[:song] if at == 0xffffffff)] ^= 16
        assert tool.check(first.sealed(damaged)) == f'data_twilight: a sum of entry {song}'

        # Ready models of another version: all of them, or one among the others.
        plan = (tool.work / 'plan.txt').read_text()
        now = f'model-version\t{first.cooked}\n'
        assert now in plan and f'version {first.cooked - 1}, but this converter and its game have version {first.cooked}. One file holds one' in \
            tool.check(first.data, plan.replace(now, f'model-version\t{first.cooked - 1}\n'))
        part = next((tool.work / 'models').glob('*.cpu'))
        old = tool.output.with_name('old.cpu')
        old.write_bytes(part.read_bytes()[:4] + struct.pack('<I', first.cooked - 1) + part.read_bytes()[8:])
        assert f'ready model {part.stem} is of version {first.cooked - 1}, but' in tool.check(first.data, plan.replace(str(part), str(old)))

        finished_banks(tool, files, first)

        # Runs cut short leave no file, and what they made counts; one process makes the same bytes.
        signal.signal(signal.SIGINT, signal.default_int_handler)  # a job in the background ignores it, and so would its children
        for number in signal.SIGKILL, signal.SIGINT:
            tool.output.unlink(missing_ok=True)
            for path in [*(tool.work / 'banks').iterdir(), *(tool.work / 'receipts').glob('archive*')]:
                path.unlink()
            tool.killed(number)
        data_twilight.steps.unfinished(tool.output, tool.work).write_bytes(b'half')  # of a run killed while it wrote
        again = tool.made(jobs=1)
        assert 'file' in again and again < archives | {'file'}, again
        assert tool.output.read_bytes() == first.data

        # One run at a time in a folder.
        with (tool.work / 'lock').open('w') as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)
            assert 'another conversion is using' in tool.refused()

        # What is not on the Mac is told with how to get it. A step that fails is
        # named, and the file that was there stays.
        assert 'no source/rg_etc1.cpp in ' in tool.refused('--etc-codec', folder)
        (folder / 'source').mkdir()
        (folder / 'source/rg_etc1.cpp').write_text('#error not the codec\n')
        assert 'converters: ' in tool.refused('--etc-codec', folder)
        assert tool.output.read_bytes() == first.data and not tool.halves()
        cut = bytearray(iso)
        at = iso.index(files['/res/Object/Odd.arc'])
        cut[at + 4:at + 8] = b'\x7f\0\0\0'
        (folder / 'made.iso').write_bytes(cut)
        assert 'damaged archive: /res/Object/Odd.arc' in tool.check(first.data)
    print('data_twilight.py: a made-up disc of', len(files), 'files and', len(LEFT_OUT), 'models')


if __name__ == '__main__':
    main()
