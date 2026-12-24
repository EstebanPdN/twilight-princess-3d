"""Tables the game reads whole from the disc keep the disc's byte order (I-PICA-68).

A native draw that reads one itself must turn it round first. Finds every table
wider than a byte and checks that its name appears only where the numbers are
turned (`mantTexCoord`) or where the GX translator turns them (GXSETARRAY with
its last argument false). A new table of the kind fails here until it is judged.
"""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2] / 'Source'
DEFINE = re.compile(r'^DEFINE_\w+_ASSET\((\w+), *([\w ]+?), ', re.M)
BYTES = {'u8', 's8', 'u8 const', 's8 const'}
JUDGED = {'l_texCoord': 'mantTexCoord'}  # table: the function that turns it


def tables(text):
    return {name: kind for name, kind in DEFINE.findall(text) if kind not in BYTES}


def problems(text):
    """What is wrong with the wide tables of one source file."""
    wrong = []
    for name, kind in tables(text).items():
        reader = JUDGED.get(name)
        if reader is None:
            wrong.append(f'{name}: {kind} read whole from the disc, not judged')
            continue
        body = re.search(rf'^static const f32\* {reader}\(\) \{{\n(.*?)^\}}\n', text, re.M | re.S)
        if not body or '__builtin_bswap32' not in body[1]:
            wrong.append(f'{name}: {reader} does not turn it')
            continue
        rest = text.replace(body[0], '')
        for line in rest.splitlines():
            if not re.search(rf'\b{name}\b', line) or line.lstrip().startswith(('#', '//', 'DEFINE_')):
                continue
            if not re.search(rf'GXSETARRAY\(\w+, {name}, .*, false\)', line) and 'GXSetArray' not in line:
                wrong.append(f'{name} read as the disc has it: {line.strip()}')
    return wrong


def main():
    seen = {}
    for file in sorted([*ROOT.glob('src/**/*.cpp'), *ROOT.glob('src/**/*.inc')]):
        text = file.read_text(errors='replace')
        if 'RelAsset' not in text and '_ASSET(' not in text:
            continue
        for name in tables(text):
            seen[name] = file.name
        bad = problems(text)
        assert not bad, f'{file.name}: {bad}'
    assert seen == {'l_texCoord': 'd_a_mant.cpp'}, seen
    # The faults the check is for.
    text = (ROOT / 'src/d/actor/d_a_mant.cpp').read_text()
    for name, broken in {
        'read as it is': text.replace('cloth.uv = mantTexCoord();', 'cloth.uv = l_texCoord;'),
        'not turned': text.replace('bits = __builtin_bswap32(bits);', ''),
        'another table': text + 'DEFINE_MANT_ASSET(l_other, u16, 4, {\n});\n',
    }.items():
        assert broken != text and problems(broken), name
    print(f'PASS {len(seen)} table wider than a byte is turned before the native draw reads it; 3 planted faults found')


if __name__ == '__main__':
    main()
