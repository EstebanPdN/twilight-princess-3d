"""Adapt pinned Dusklight hook registrations to the 3DS game's source definitions."""

import re

from hooks import EXCLUDED


# These three DEFINE_HOOK_SYMBOLs name mangled overloads rather than source names.
SYMBOLS = {
    'setNextStage_sig': ('dComIfGp_setNextStage', 11),
    'setEmptyBottle_noarg_sig': ('dSv_player_item_c::setEmptyBottle', 0),
    'dMenu_Ring_c__destructor_sig': ('dMenu_Ring_c::~dMenu_Ring_c', 0),
}

# Included source fragments, not separate translation units.
FRAGMENTS = {
    'd/actor/d_a_alink.cpp': 'd/actor/d_a_alink_demo.inc',
    'd/actor/d_a_npc.cpp': 'd/actor/d_a_npc4.cpp',
}


def _instrument(key, phases, signature, body, result_type, function, params, names):
    # Match mods::HookImpl: args are addresses of values, including the implicit
    # object, except for the static layer selector. Pre may rewrite arguments.
    addresses = [f'(void*)&{name}' for name in names]
    setup = ''
    if '::' in function and function != 'dComIfG_play_c::getLayerNo_common_common':
        setup += '    auto randoSelf = this;\n'
        addresses.insert(0, '&randoSelf')
    if addresses:
        setup += '    void* randoArgs[] = {' + ', '.join(addresses) + '};\n'
    args = 'randoArgs' if addresses else 'nullptr'
    value = result_type != 'void'
    if value:
        setup += f'    {result_type} randoResult{{}};\n'
    ret = '&randoResult' if value else 'nullptr'
    dispatch = f'("{key}", {args}, {ret})'
    pre = 'randomizer::hooks::pre' + dispatch
    finish = 'return randoResult;' if value else 'return;'
    start = signature + '\n#if defined(DUSK_RANDO)\n'
    if 'POST' not in phases:
        return (start + '    if (dusk::rando::active()) {\n' + setup +
                f'        if ({pre}) {finish}\n    }}\n#endif' + body)

    # Local returns must still run post, even on HOOK_SKIP_ORIGINAL. Pass the
    # parameters by value again so post sees pre's arguments, not body locals.
    start += '    const bool randoActive = dusk::rando::active();\n' + setup
    if 'PRE' in phases:
        start += f'    if (!randoActive || !{pre})\n'
    assign = 'randoResult = ' if value else ''
    start += f'    {assign}[&]({params}) -> {result_type} {{\n#endif'
    return (start + body[:-1] + '#if defined(DUSK_RANDO)\n' +
            f'    }}({", ".join(names)});\n' +
            f'    if (randoActive) randomizer::hooks::post{dispatch};\n' +
            f'    {finish}\n#endif\n}}')


def adapt_game(src, out, game):
    hooks = (src / 'src/hooks.cpp').read_text()
    targets = {}
    for token, key in re.findall(r'^DEFINE_HOOK(?:_SYMBOL)?\(([^,]+),.*?\b(\w+)\);', hooks, re.M):
        if key in EXCLUDED:
            continue
        owner, _, name = token.strip('&"').rpartition('#')
        name, arity = SYMBOLS.get(name, (name, None))
        targets[name] = (key, owner, arity)
    phases = {}
    for phase, key in re.findall(r'^\s+ADD_HOOK_(PRE|POST|REPLACE)\((\w+),', hooks, re.M):
        if key not in EXCLUDED:
            phases.setdefault(key, set()).add(phase)
    if phases.keys() != {entry[0] for entry in targets.values()}:
        raise ValueError('Hook definitions and registrations disagree')

    # Top-level definitions in these sources end with a column-zero brace.
    # A brace counter would mishandle mutually exclusive preprocessor branches.
    names = '|'.join(map(re.escape, targets))
    definition = re.compile(rf'^((?:static )?(?:(\w+\*?) )?({names})\(([^;{{}}()]*)\)(?: const)? \{{)(.*?^\}})', re.M | re.S)
    seen = set()

    def replace(match):
        signature, result_type, function, params, body = match.groups()
        key, owner, arity = targets[function]
        args = [param.split()[-1] for param in params.split(',')] if params else []
        if owner and owner != 'src/' + unit or arity is not None and len(args) != arity:
            return match[0]
        if key in seen:
            raise ValueError(f'Ambiguous hook target {key} in {unit}')
        seen.add(key)
        return _instrument(key, phases[key], signature, body, result_type or 'void', function, params, args)

    # Most implementation paths mirror the hook translation unit's includes.
    units = {name + '.cpp' for name in re.findall(r'^#include "(\w+/[\w/]+)\.h"', hooks, re.M)}
    units.update(('d/d_com_inf_game.cpp', 'd/d_stage.cpp', 'd/d_a_itembase_static.cpp',
                  'd/actor/d_a_obj_gb.cpp', 'Z2AudioLib/Z2SceneMgr.cpp', *FRAGMENTS))
    units.difference_update(FRAGMENTS.values())
    manifest = ['set(DUSK_RANDO_ORIGINALS)', 'set(DUSK_RANDO_REPLACEMENTS)']
    for unit in sorted(units):
        original = game / 'src' / unit
        text = original.read_text()
        if unit in FRAGMENTS:
            fragment = game / 'src' / FRAGMENTS[unit]
            text = text.replace(f'#include "{FRAGMENTS[unit]}"', fragment.read_text())
            manifest.append(f'set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "{fragment}")')
        before = len(seen)
        text = definition.sub(replace, text)
        if len(seen) == before:
            continue
        dest = out / 'game/src' / unit
        dest.parent.mkdir(parents=True, exist_ok=True)
        text = '#include "helpers/rando.h"\n' + text
        if not dest.exists() or dest.read_text() != text:
            dest.write_text(text)
        manifest.extend((f'list(APPEND DUSK_RANDO_ORIGINALS "{original}")',
                         f'list(APPEND DUSK_RANDO_REPLACEMENTS "{dest}")',
                         f'set_property(SOURCE "{dest}" APPEND PROPERTY INCLUDE_DIRECTORIES "{original.parent}")'))
    if missing := phases.keys() - seen:
        raise ValueError(f'Missing hook targets: {sorted(missing)}')
    (out / 'sites.cmake').write_text('\n'.join(manifest) + '\n')
