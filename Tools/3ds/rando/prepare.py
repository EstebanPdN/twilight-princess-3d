"""Prepare the external v1.0.5 runtime inside a private ARM build directory."""
from pathlib import Path
import json
import re
import yaml
import shutil
import subprocess
import sys

import hooks
import items
import messages
import seed
import sites


def require_revision(tree, expected):
    actual = subprocess.check_output(['git', '-C', tree, 'rev-parse', 'HEAD'], text=True).strip()
    if actual != expected:
        raise ValueError(f'{tree}: expected {expected}, got {actual}')
    subprocess.run(['git', '-C', tree, 'diff', '--quiet', 'HEAD', '--', 'src', 'sdk', 'generator'], check=True)


def section(source, start, end):
    pos = source.index(start)
    return source[pos:source.index(end, pos)]


def runtime(src, out, sdk):
    # The desktop SDK requires 64-bit pointers. Only its plain reward records
    # participate in the native resolver; no service handles or plugin ABI.
    records = (sdk / 'sdk/include/mods/svc/item.h').read_text()
    types = section(records, 'typedef struct ItemCheckInfo', '/* Return true')
    types += section(records, 'typedef enum ItemGiveOrigin', '} ItemGiveInfo;') + '} ItemGiveInfo;\n'
    session = (src / 'src/session.cpp').read_text()
    resolver = section(session, 'struct DerivedKey', 'bool activateSeed(')
    resolver = resolver.replace('ModContext*, ', '').replace(', void*) {', ') {')
    setup = section(session, 'void setupRandomizerFile()', 'void registerStageEdits()')
    setup = setup.replace('    mods::log::debug("Created Rando Save");\n', '')
    (out / 'src/session.inc').write_text(types + resolver + setup)

    # Keep the upstream goal checks, time, respawns, entrance logic and traps.
    # The host or the companion generates the seed. The session owns activation.
    source = (src / 'src/randomizer_context.cpp').read_text()
    body = section(source, 'RandomizerState g_randomizerState;', 'bool randomizer_IsActive()')
    body += section(source, 'int randomizer_getItemAtLocation(', 'stage_tgsc_data_class parseObjData(')
    body = body.replace('        mods::log::debug("Skipping next entrance override");\n', '')
    # Record only the official lookup's hits (including layer -1 fallback).
    anchor = '        // If this is our starting spawn'
    if body.count(anchor) != 1:
        raise ValueError('Missing entrance transition hook')
    body = body.replace(anchor, '        pendingEntrance(override, newOverride, pointNo);\n' + anchor)
    stage_enum = section((src / 'src/stages.h').read_text(), 'Lakebed_Temple =', '}')
    names = [row.split('=')[0].strip().replace('_', ' ') for row in stage_enum.split(',') if row.strip()]
    (out / 'src/stage_names.inc').write_text(',\n'.join(map(json.dumps, names)))
    (out / 'src/context.inc').write_text(body)
    shutil.copyfile(src / 'generator/utility/crc32.hpp', out / 'src/crc32.hpp')


def tracker(src, target):
    # Same precedence as v1.0.5 isLocationMetadataObtained. Only include
    # checks with a real completion flag, never portals or logic-only nodes.
    rows = []
    for location in yaml.safe_load((src / 'generator/data/locations.yaml').read_bytes()):
        name, meta = location['Name'], location['Metadata']
        if 'None' in meta:
            continue
        for field, kind in [('Chest', 'chest'), ('Poe', 'switchBit'), ('Freestanding Item', 'item'),
                            ('Event Flag', 'event'), ('Golden Wolf', 'event'), ('Switch Flag', 'switchBit'),
                            ('Item Flag', 'item'), ('Twilit Insect', 'chest')]:
            if field not in meta:
                continue
            value = meta[field]
            if isinstance(value, list):
                value = value[0]
            if name == 'Forest Temple Big Baba Key':
                kind = 'chest'
            stage = 0 if kind == 'event' else value['Stage']
            flag = value if field == 'Event Flag' else value['Tbox Id' if field == 'Chest' else 'Flag']
            lo, hi = {'event': (0, 65535), 'chest': (0, 63), 'item': (128, 159),
                      'switchBit': (0, 127)}[kind]
            if not lo <= flag <= hi:
                raise ValueError(f'Bad {field} flag: {name}')
            rows.append(f'{{{json.dumps(name)}, Kind::{kind}, {stage}, {flag}}},\n')
            break
        else:
            raise ValueError(f'Unknown tracker metadata: {name}')
    (target / 'tracker.inc').write_text(''.join(rows))

    # The upstream tracker walks the live inventory and adds world item
    # pointers. Accumulate the identical item IDs without retaining a World.
    tools = (src / 'src/tools.cpp').read_text()
    inventory = section(tools, '    // Item wheel items', '    return pool;')
    ids = {row['Name']: row['Id'] for row in yaml.safe_load((src / 'generator/data/items.yaml').read_bytes())}
    inventory = re.sub(r'"([^"]+)"', lambda m: str(ids[m[1]]), inventory)
    inventory = inventory.replace('std::unordered_map<int, std::string>', 'const std::pair<int, int>')
    inventory = inventory.replace('RegionItemNameMap = {', 'RegionItemNameMap[] = {')
    inventory = re.sub(r'pool\.push_back\(world->GetItem\((\w+), true\)\);', r'++counts[\1];', inventory)
    inventory = inventory.replace('isTempleBigKeyFound(stage)', 'dComIfGs_isDungeonItemBossKey(stage)')
    inventory = inventory.replace('i < dItemNo_Randomizer_F_MAYFLY_e', 'i <= dItemNo_Randomizer_F_MAYFLY_e')
    inventory = inventory.replace('i < dItemNo_Randomizer_HORSE_FLUTE_e', 'i <= dItemNo_Randomizer_HORSE_FLUTE_e')
    if 'world->' in inventory:
        raise ValueError('Unbound tracker item')
    (target / 'inventory.inc').write_text(inventory)


def prepare(src, sdk, path, out, game):
    require_revision(src, '275ed8740969f9f418d187f3a333f558cd399874')
    require_revision(sdk, 'b245c6bef8b4a370afb2453104a585dd41c97676')
    target = out / 'src'
    target.mkdir(parents=True, exist_ok=True)
    for file in ('randomizer_context.hpp', 'flags.cpp', 'flags.h', 'item_ids.h', 'item.hpp',
                 'stages.h', 'stages.cpp', 'verify_item_functions.h', 'verify_item_functions.cpp'):
        shutil.copyfile(src / 'src' / file, target / file)
    if path:
        seed.generate(path, target)
    tracker(src, target)
    items.generate(src, out)
    hooks.generate(src, out)
    messages.generate(src, out, sdk)
    runtime(src, out, sdk)
    sites.adapt_game(src, out, game)


if __name__ == '__main__':
    prepare(*(Path(arg).resolve() if arg else None for arg in sys.argv[1:]))
