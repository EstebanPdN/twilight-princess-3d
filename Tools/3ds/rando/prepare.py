"""Prepare the external randomizer runtime inside a private ARM build directory."""
from pathlib import Path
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
    (out / 'src/context.inc').write_text(body)
    shutil.copyfile(src / 'generator/utility/crc32.hpp', out / 'src/crc32.hpp')


def prepare(src, sdk, path, out, game):
    require_revision(src, '1f24e81303536db4b77f49d057a8ec1f11162000')
    require_revision(sdk, 'cc279a3f3098c91caedced0031e3462bdfa2373b')
    target = out / 'src'
    target.mkdir(parents=True, exist_ok=True)
    for file in ('randomizer_context.hpp', 'flags.cpp', 'flags.h', 'item_ids.h', 'item.hpp',
                 'stages.h', 'stages.cpp', 'verify_item_functions.h', 'verify_item_functions.cpp'):
        shutil.copyfile(src / 'src' / file, target / file)
    if path:
        seed.generate(path, target)
    items.generate(src, out)
    hooks.generate(src, out)
    messages.generate(src, out, sdk)
    runtime(src, out, sdk)
    sites.adapt_game(src, out, game)


if __name__ == '__main__':
    prepare(*(Path(arg).resolve() if arg else None for arg in sys.argv[1:]))
