"""Pack the format 3 RandomizerContext for the native game, not a spoiler log.

The fixed build reads <hash>/seed.dat here. The New 3DS companion
packs the same fields directly from the generated context in host/pack.cpp.
"""
import base64
import hashlib
from pathlib import Path
import struct

import yaml


LANGUAGES = ('english', 'german', 'french', 'spanish', 'italian', 'dutch', 'japanese')
STYLE = ('eventLabelId', 'speaker', 'boxKind', 'drawType', 'boxPosition', 'lineAlignment',
         'speakerMood', 'cameraAttr', 'talkAnim', 'faceAnim', 'trailingData')


class SeedLoader(yaml.BaseLoader):
    # Preserve numeric-looking actor byte strings, including leading zeroes.
    def construct_mapping(self, node, deep=False):
        result = super().construct_mapping(node, deep)
        if len(result) != len(node.value):
            raise ValueError('duplicate seed field')
        return result

    def compose_node(self, parent, index):
        if self.check_event(yaml.AliasEvent):
            raise ValueError('seed data cannot contain aliases')
        return super().compose_node(parent, index)


def pack(seed, name):
    if seed['formatVersion'] != '3' or not name:
        raise ValueError('expected a Dusklight Randomizer format 3 seed in its original hash folder')
    data = bytearray()

    def put(fmt, *values):
        data.extend(struct.pack('<' + fmt, *(int(v) for v in values)))

    def binary(value):
        put('H', len(value))
        data.extend(value)

    def text(value):
        binary(value.encode('utf-8'))

    def entries(value):
        put('H', len(value))
        return value.items() if isinstance(value, dict) else value

    def actor(row, addition=False):
        raw = bytes.fromhex(row['data'].removeprefix('0x'))
        if len(raw) not in ((32, 35) if addition else (1, 32, 35)):
            raise ValueError('bad actor patch size')
        binary(raw)
        text(row.get('flow', ''))

    def reference(value):
        if value.isdecimal():
            put('BH', 1, value)
        else:
            put('B', 0)
            text(value)

    def message(value):
        binary(base64.b64decode(''.join(value.split()), validate=True))

    def entrance(value):
        # Upstream writes a little-endian bit_cast<uint64_t> of eight bytes.
        v = int(value)
        if v & 255 >= 78 or v & 0xffff0000ff000000:
            raise ValueError('invalid entrance destination')
        put('Q', v)

    text(name)
    put('BB', seed['mStartHour'], seed['mMapBits'])
    if set(map(int, seed['mSettings'])) != set(range(18)):
        raise ValueError('incomplete randomizer settings')
    for key, value in entries(seed['mSettings']):
        put('ii', key, value)
    for flag in entries(seed['mStartEventFlags']):
        put('H', flag)
    for region, flags in entries(seed.get('mStartRegionFlags', {})):
        put('B', region)
        for flag in entries(flags):
            put('B', flag)
    for item in entries(seed.get('mStartingInventory', [])):
        put('B', item)
    if not seed['mTreasureChestOverrides'] or not seed['mItemLocations']:
        raise ValueError('missing item locations')
    for table, fmt in [('TreasureChest', 'HB'), ('Poe', 'HB'), ('FreestandingItem', 'HB'),
                       ('BugReward', 'BB'), ('SkyCharacter', 'HB'), ('GoldenWolf', 'HB'),
                       ('Shop', 'IB'), ('TwilitInsect', 'HH')]:
        for key, value in entries(seed.get('m' + table + 'Overrides', {})):
            put(fmt, key, value)
    for key, row in entries(seed['mItemLocations']):
        text(key)
        put('BBH', row['itemId'], row['stage'], row['flag'])
    for key, patches in entries(seed.get('mObjectPatches', {})):
        put('I', key)
        for crc, row in entries(patches):
            put('I', crc)
            actor(row)
    for key, rows in entries(seed.get('mObjectAdditions', {})):
        put('I', key)
        for row in entries(rows):
            actor(row, True)
    for row in entries(seed.get('mFlowNodes', [])):
        put('BBI', ('message', 'branch', 'event').index(row['type']), row['group'], row['parameters'])
        reference(row['patchIndex'] if 'patchIndex' in row else row['name'])
        text(row.get('operation', ''))
        reference(row.get('message', ''))
        reference(row.get('next', ''))
        for value in entries(row.get('results', [])):
            reference(value)
    for row in entries(seed.get('mCustomMessages', [])):
        put('B', row['group'])
        text(row['name'])
        put('H9BH', *(row['style'][key] for key in STYLE))
        for language, value in entries(row['text']):
            put('B', LANGUAGES.index(language))
            message(value)
    for language, texts in entries(seed['mTextOverrides']):
        put('B', LANGUAGES.index(language))
        for key, value in entries(texts):
            put('I', key)
            message(value)
    for key, value in entries(seed.get('mEntranceOverrides', {})):
        entrance(key)
        entrance(value)
    for key, value in entries(seed['mReturnToPlaceOverrides']):
        put('B', key)
        entrance(value)
    return data


def generate(path: Path, out: Path):
    if path.stat().st_size > 4 * 1024 * 1024:
        raise ValueError('seed.dat exceeds 4 MiB')
    seed = yaml.load(path.read_bytes(), Loader=SeedLoader)
    data = pack(seed, path.parent.name)
    identity = hashlib.sha256(data).hexdigest()[:16]
    (out / 'seed.inc').write_text(''.join(','.join(map(str, data[i:i+32])) + ',\n'
                                         for i in range(0, len(data), 32)))
    (out / 'seed_id.h').write_text(f'#define DUSK_RANDO_ID "{identity}"\n')
    print(f'Dusklight Randomizer: {len(data)} bytes of seed data, save directory {identity}')
