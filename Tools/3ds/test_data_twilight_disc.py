#!/usr/bin/env python3
"""The whole way from your disc to the game, on a small cut of the disc:
data_twilight.py makes the file, the game's own code reads it back
(read_data_twilight.cpp), and every byte is compared with the loose files.
Then the file is damaged in several places, and each one has to be refused.

  python3 -I Tools/3ds/test_data_twilight_disc.py --iso game.iso [--work DIR] [--jobs N] [--banks DIR]

The cut has ten archives of each kind, a whole stage and a scene. --work keeps
its results for another run; --banks is a folder of .dna banks made by hand
with this converter, to compare those of the cut with. Private data, two
minutes, and needs a disc image."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import cook_models
from j3d_native_materials import convert as material_bank
from j3d_native_textures import convert as texture_bank
from list_stage_spawns import rarc_files, read_fst, yaz0
from test_data_twilight import BLOCK, File, disc, sum_of, u16, u32

# The scene has all that a bank can hold, and so have few others (kinds()).
SCENE = 'Demo18_00'
OBJECTS = (SCENE,
           'AlAnm',      # its files are packed one by one inside the archive
           'CrvFence',   # models whose names have no extension
           'Horse',
           'Kmdl',       # Link: a face, and patterns for his eyes and mouth
           'Midna',
           'Obj_kn2',    # sixteen signs with the images of another model
           'Sample',     # two models without a bank
           'T_Maki1',    # firewood with an image of the village's archive
           'Y_icecube')
STAGE = 'F_SP103'  # the village, whole; of the others the first room
STAGES = STAGE, 'D_MN01', 'D_MN05', 'D_MN10', 'D_SB01', 'F_SP104', 'F_SP108', 'F_SP117', 'F_SP122', 'R_SP300'


def cut(files):
    """The paths of the cut: the named ones, and of each other kind of file ten, from the smallest to the largest."""
    taken = [f'/res/Object/{name}.arc' for name in OBJECTS] + ['/res/Layout/clctres.arc', '/res/Layout/clctresR.arc', '/RELS.arc']
    kinds = {}
    for path, (_, size) in files.items():
        if path.startswith('/res/Stage/'):
            if path.split('/')[3] in STAGES:
                kinds.setdefault(path.split('/')[3], []).append(path)
        elif path not in taken and not path.startswith('/res/Object/') and size < 8 << 20:  # not the film
            kinds.setdefault((*path.split('/')[1:3], path.rsplit('.', 1)[-1]), []).append(path)
    for kind, paths in kinds.items():
        if kind in STAGES:
            taken += sorted(paths) if kind == STAGE else [path for path in sorted(paths) if path.endswith('STG_00.arc')] + sorted(paths)[:1]
        else:
            paths.sort(key=lambda path: (files[path][1], path))
            taken += paths[::max(1, len(paths) // 10)][:10]
    return dict.fromkeys(path for path in files if path in taken)


# ---- What the file should have, from the loose files and the words of DATA_FILE_FORMAT.md
def sections(model):
    at, found = 32, {}
    for _ in range(u32(model, 12)):
        found[model[at:at + 4]] = at
        at += u32(model, at + 4)
    return found


def bends(model):
    """A material with an indirect stage."""
    at = sections(model).get(b'MAT3')
    stages = at is not None and u32(model, at + 0x18)
    return bool(stages) and stages - u32(model, at + 0x14) > 4 and any(model[at + stages + 0x138 * n] for n in range(u16(model, at + 8)))


def borrows(model):
    """An image that is only a name."""
    at = sections(model).get(b'TEX1')
    return at is not None and any(not u32(model, at + u32(model, at + 12) + 32 * n + 28) for n in range(u16(model, at + 8)))


def of_a_face(name):
    for word in re.split(r'[_.\-]', name.lower()):
        if len(word) < 16 and (word in ('face', 'kao', 'eye', 'eyes', 'eyebrow', 'mouth', 'lip', 'iris', 'pupil', 'highlight02') or
                               word.startswith(('eyeball', 'eyelid'))):
            return True
    return False


def as_stored(model, number, whole):
    """The model with its tag and, unless `whole`, without its pictures."""
    out = bytearray(model)
    out[0x10:0x1c] = b'DLID' + struct.pack('>I', number) + hashlib.sha256(model).digest()[:4]
    at = sections(model).get(b'TEX1')
    count = 0 if at is None else u16(model, at + 8)
    if whole or not count:
        return out
    headers, names = at + u32(model, at + 12), at + u32(model, at + 16)
    out[headers + 32 * count:names] = bytes(names - headers - 32 * count)
    for n in range(count):
        header = headers + 32 * n
        text = names + u16(model, names + 6 + 4 * n)
        width, height, image = u16(model, header + 2), u16(model, header + 4), u32(model, header + 28)
        if of_a_face(model[text:model.index(b'\0', text)].decode('shift_jis', 'replace')) and model[header] == 14 and image and \
                all(8 <= side <= 256 and not side & side - 1 for side in (width, height)):
            begin, size = header + image, width * height // 2
            out[begin:begin + size] = model[begin:begin + size]
    return out


def compare_archive(got, loose, path, numbers, convertible, count):
    mine, right = list(rarc_files(got)), list(rarc_files(loose))
    assert [name for name, _ in mine] == [name for name, _ in right], path
    original = {}
    for name, packed in right:
        data = yaz0(packed)
        if data[:4] == b'J3D2':
            original[name] = data[:u32(data, 8)]
    lender = any(bends(model) and borrows(model) for model in original.values())
    for (name, here), (_, packed) in zip(mine, right):
        data = yaz0(packed)
        if name not in original:
            assert here == packed, (path, name)
            count['other files in archives'] += 1
            continue
        model, here = original[name], yaz0(here)
        sha = hashlib.sha256(model).hexdigest()
        whole = lender or bends(model) or sha not in convertible
        assert here[:len(model)] == as_stored(model, numbers[sha], whole) and here[len(model):] == data[len(model):], (path, name)
        count['models with their pictures' if whole else 'models without'] += 1


def compare(file, read, files, work):
    """All that the game read against the loose files."""
    count = Counter()
    rows = json.loads((work / 'report.json').read_text())['models']
    numbers = {row[0].hex(): number for number, row in enumerate(file.models)}
    for path, loose in files.items():
        got = (read / 'disc' / path[1:]).read_bytes()
        if path.endswith('.map'):
            assert not got and loose
        elif path.endswith('.arc'):
            loose = yaz0(loose)
            assert len(got) == len(loose), path
            compare_archive(got, loose, path, numbers, {row['source_sha256'] for row in rows if 'bank_key' in row}, count)
        else:
            assert got == loose, path
        count['disc files'] += 1
    for folder, kind in (work / 'models', '*.?pu'), (work / 'small', '*'):
        loose = {path.name: path.read_bytes() for path in folder.glob(kind)}
        assert loose and loose == {path.name: path.read_bytes() for path in (read / folder.name).iterdir()}
        count[{'models': 'parts of ready models', 'small': 'small banks'}[folder.name]] = len(loose)
    return count


def kinds(files, rows, decode):
    """How many models of the cut have each kind of content."""
    count = Counter()
    for row in rows:
        for kind, there in (('texture patterns', row.get('pattern_units')), ('paired images', row.get('paired_images')), ('bending meshes', row.get('deform_bytes')),
                            ("a stage's images", row.get('stage_dependencies')), ("a neighbour's images", row.get('share_dependencies'))):
            count[kind] += bool(there)
    for _, model in rarc_files(yaz0(files[f'/res/Object/{SCENE}.arc'])):
        if model[:4] == b'J3D2':
            _, made = material_bank(model, allow_normalized_arithmetic=True, preserve_color_parameters=True, allow_native_temporaries=True, allow_multipass=True)
            count['two alpha ranges'] += any(p['operation'] == 'alpha range' for m in made['materials'] for p in m.get('passes', ()))
            with tempfile.TemporaryDirectory() as folder:
                _, images = texture_bank(model, decode, Path(folder), None, compact=True, world_levels={}, pairs=made['image_pairs'], unread=made['unread_images'])
            count['levels drawn by hand'] += any(image.get('drawn_levels') for image in images['images'])
    return count


# ---- Damage -----------------------------------------------------------------
class Damage:
    def __init__(self, file):
        self.file, self.data = file, bytearray(file.data)

    def flip(self, at):
        self.data[at] ^= 0x10
        return self

    def header(self, at, value):
        struct.pack_into('<I', self.data, at, value)
        struct.pack_into('<I', self.data, 508, sum_of(self.data[:508]))
        return self

    def tag(self, entry, tag, other):
        """Another tag in an entry's first block, and every sum right."""
        file = self.file
        begin, _, _, block = file.entries[entry]
        length = file.blocks[block][0] & 0x7fffffff
        at = file.data.index(tag, begin, begin + length)  # the packer leaves the first one as it is
        self.data[at:at + 12] = other
        row = file.at + file.tables[1][0] + 8 * block + 4
        struct.pack_into('<I', self.data, row, sum_of(self.data[begin:begin + length]))
        return self.header(28, sum_of(self.data[file.at:file.at + len(file.index)]))


def damages(file, places):
    """{what is wrong: (the file, what the game says)}"""
    archive, hands = places['/res/Object/Midna.arc'], '/res/Object/Midna.arc/s_md_hands.bmd: '  # its first model
    contents = file.entry(archive)
    tag = contents[contents.index(b'DLID'):][:12]
    number = u32(tag, 4)
    ready = next(row for row in file.models if row[2] != 0xffffffff)
    # The longest sound of the cut: played as it comes, and refused after an error of the card.
    song = max((row for row, entry in enumerate(file.entries) if entry[3] == 0xffffffff), key=lambda row: file.entries[row][1])
    piece = sum(-(-count // BLOCK) for _, count, _, first in file.entries[:song] if first == 0xffffffff) + 1
    assert file.entries[song][1] > 2 * BLOCK
    broken = 'the file: data.twilight is damaged or incomplete'
    return {
        'a byte of the header': (Damage(file).flip(100), [broken]),
        'a byte of the index': (Damage(file).flip(file.at + len(file.index) // 2), [broken]),
        'a byte of an archive': (Damage(file).flip(file.entries[archive][0] + 40), [f'/res/Object/Midna.arc: data.twilight is damaged (block {file.entries[archive][3]}).']),
        'the tag of a model': (Damage(file).tag(archive, tag, tag[:4] + struct.pack('>I', number ^ 1) + tag[8:]),
                               [hands + 'its tag is not one of this file', hands + 'the file has no ready model with this identity']),
        'a byte of a ready model': (Damage(file).flip(file.entries[ready[2] + 1][0] + 40), ['its ready model cannot be read', f'ready model {ready[0].hex()}: cannot be read']),
        'a byte of a song': (Damage(file).flip(file.entries[song][0] + BLOCK + 40), [f'entry {song} by its sums: data.twilight is damaged (block {len(file.blocks) + piece}).']),
        'the last 4 bytes gone': (file.data[:-4], [broken]),
        'another version of the file': (Damage(file).header(8, 1), ['the file: data.twilight is version 1, this game reads version 2.']),
        'models of another version': (Damage(file).header(12, file.cooked - 1), [f'the file: data.twilight has models of version {file.cooked - 1},'])}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--iso', type=Path, required=True)
    parser.add_argument('--work', type=Path)
    parser.add_argument('--jobs', type=int, default=3)
    parser.add_argument('--banks', type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as folder:
        folder = (args.work or Path(folder)).resolve()
        folder.mkdir(parents=True, exist_ok=True)
        with args.iso.open('rb') as whole:
            places = read_fst(whole)
            files = cut(places)
            for path in files:
                whole.seek(places[path][0])
                files[path] = whole.read(places[path][1])
        image, places = disc(files)
        iso, output, work = folder / 'cut.iso', folder / 'cut.twilight', folder / 'work'
        if not iso.is_file() or iso.read_bytes() != image:
            iso.write_bytes(image)
        archives = [path for path in files if path.endswith('.arc')]
        print(f'{len(files)} files, {len(archives)} archives, {len(image)} bytes', flush=True)
        subprocess.run([sys.executable, '-I', HERE / 'data_twilight.py', '--iso', iso, '--any-contents', '--output', output, '--work', work, '--jobs', str(args.jobs)], check=True)

        file = File(output)
        rows = json.loads((work / 'report.json').read_text())['models']
        found = kinds(files, rows, work / 'tools/decode')
        print('models with', ', '.join(f'{kind}: {number}' for kind, number in found.items()))
        assert all(found.values())

        # The game reads all of it, and it is the loose files.
        reader, read = folder / 'read_data_twilight', folder / 'read'
        cook_models.build(HERE / 'read_data_twilight.cpp', reader, '-O2', str(cook_models.NATIVE / 'runtime/disc.cpp'))
        shutil.rmtree(read, ignore_errors=True)
        done = subprocess.run([reader, output, read], capture_output=True, text=True)
        lines = done.stdout.splitlines()
        # Those that have no bank, or only under the names they get with the images of others.
        without = [f'not ready by itself {row["archive"]}/{row["model"]}' for row in rows if row.get('bank_key') != row['source_sha256']]
        assert not done.returncode and sorted(lines[:-1]) == sorted(without), done.stdout + done.stderr
        print(lines[-1])
        print('the same as the loose files:', ', '.join(f'{number} {what}' for what, number in compare(file, read, files, work).items()))
        checked, _ = cook_models.run('check', work / 'packs', iso, [work / 'report.json'], read / 'models', args.jobs, work / 'tools/cook_models')
        lists = len(list((work / 'levels').glob('*.dna')))
        assert lists
        print(f'{len(checked)} ready models adopted by the store, {lists} with lists of fewer triangles: no difference from their loaded banks')
        if args.banks:
            both = [path for path in (work / 'banks').glob('*.dna') if (args.banks / path.name).is_file()]
            other = [path.name for path in both if path.read_bytes() != (args.banks / path.name).read_bytes()]
            print(f'{len(both)} banks are also in {args.banks.name}/, {len(other)} of them different', *other)

        # Damaged, it is refused, and only where it is damaged.
        bad, spoiled = folder / 'damaged.twilight', folder / 'spoiled'
        for what, (data, wanted) in damages(file, places).items():
            bad.write_bytes(data.data if isinstance(data, Damage) else data)
            shutil.rmtree(spoiled, ignore_errors=True)
            done = subprocess.run([reader, bad, spoiled], capture_output=True, text=True)
            said = done.stdout.replace(',\n', ', ').splitlines()
            said = [line[8:] for line in said if line.startswith('refused ')]
            assert done.returncode == 1 and len(said) >= len(wanted) and all(any(words in line for line in said) for words in wanted) and \
                all(any(words in line for words in wanted) for line in said), (what, done.stdout + done.stderr)
            check = subprocess.run([work / 'tools/data_twilight', 'check', work / 'plan.txt', bad, '2'], capture_output=True, text=True)
            assert check.returncode and check.stderr
            print(f'{what}\n    the game:  ' + '\n               '.join(said) + '\n    the maker: ' + check.stderr.strip())
        bad.unlink()
        shutil.rmtree(spoiled, ignore_errors=True)


if __name__ == '__main__':
    main()
