"""Bind the pinned randomizer callbacks directly to the 3DS game call sites."""

import re

import yaml


# File selection is native; the desktop resource service supplies the custom BTIs.
EXCLUDED = {
    'dFile_select_c__selectDataNameMove', 'dFile_select_c__dataSelect',
    'dFile_info_c__setSaveData', 'readItemTexture',
}


def _ring_text(src):
    # Keep the same order as dSv_player_config_c, followed by the Japanese edition.
    rows = []
    for language in ('english', 'german', 'french', 'spanish', 'italian', 'japanese'):
        path = src / 'generator/data/text/languages' / (language + '.yaml')
        data = yaml.load(path.read_text(encoding='utf-8'), Loader=yaml.BaseLoader)
        encoding = 'shift_jis' if language == 'japanese' else 'cp1252'
        row = []
        for label in ('Dungeon Item Inventory Text', 'Dungeon Item Additional Info Text',
                      'Quest Item Switch Toggle Text', 'Dungeon Item Inventory Yes Text',
                      'Dungeon Item Inventory No Text'):
            # J2D consumes font bytes, not UTF-8. Three octal digits cannot
            # swallow a following digit or turn a Shift-JIS trail byte into an escape.
            value = data[label]['Standard']['Text'].encode(encoding)
            literal = ''.join(chr(b) if 32 <= b < 127 and b not in (34, 92) else f'\\{b:03o}'
                              for b in value)
            row.append(f'"{literal}"')
        rows.append('    {' + ', '.join(row) + '},')
    return '''
struct RingText { const char *inventory, *toggle, *quest, *yes, *no; };
constexpr RingText labels[] = {
''' + '\n'.join(rows) + '''
};
const RingText& ringText() {
    return labels[g_MsgObject_HIO_c.mBoxTalkScaleX == 1.1f ? 5 : dComIfGs_getPalLanguage()];
}
const char* ringYesNo(bool flag) { return flag ? ringText().yes : ringText().no; }
'''


def _dispatch(source):
    entries = re.findall(r'^ +ADD_HOOK_(PRE|POST|REPLACE)\((\w+), (\w+)\)', source, re.M)
    declared = set(re.findall(r'^DEFINE_HOOK(?:_SYMBOL)?\(.*?, (\w+)\);', source, re.M))
    if len(entries) != 103 or declared != {key for _, key, _ in entries}:
        raise ValueError('Unexpected randomizer hook registrations')
    result = []
    for phase, result_type in [('pre', 'bool'), ('post', 'void')]:
        rows = []
        for kind, key, callback in entries:
            if key in EXCLUDED or (kind == 'POST') != (phase == 'post'):
                continue
            if kind == 'REPLACE':
                callback = f'[](void** a, void* r) {{ {callback}(a, r); return true; }}'
            rows.append(f'        {{"{key}", {callback}}},')
        result.append(f'''
{result_type} {phase}(const char* key, void** args, void* ret) {{
    struct Entry {{ const char* key; {result_type} (*call)(void**, void*); }};
    static constexpr Entry table[] = {{
''' + '\n'.join(sorted(rows)) + '''
    };
    auto it = std::lower_bound(std::begin(table), std::end(table), key,
        [](const Entry& entry, const char* name) { return std::strcmp(entry.key, name) < 0; });
    if (it != std::end(table) && std::strcmp(it->key, key) == 0)
        return it->call(args, ret);
''' + ('    return false;\n' if phase == 'pre' else '') + '}\n')
    return ''.join(result)


def generate(src, out):
    source = (src / 'src/hooks.cpp').read_text(encoding='utf-8')
    includes = source[:source.index('DEFINE_HOOK(')]
    includes = re.sub(r'^#include ["<](?:session.hpp|ui/rando_config.hpp|draw.hpp|'
                      r'\.\./generator/utility/text.hpp|mods/svc/\w+.hpp|d/d_file_sel\w+.h)[">]\n',
                      '', includes, flags=re.M)
    includes += '''#include "JSystem/J2DGraph/J2DOrthoGraph.h"
#include <algorithm>
#include <cstring>
#include <set>

namespace randomizer::hooks {
namespace {
template<class T> T& arg_ref(void** args, int i) { return *static_cast<T*>(args[i]); }
template<class T> T arg(void** args, int i) { return arg_ref<T>(args, i); }
'''
    # Keep the original callback bodies and state, without registration or service arguments.
    body = source[source.index('bool isInZ2SceneMgrSetSceneName'):source.index('ModResult initialize()')]
    body = (body[:body.index('const std::map<u8, const char*> kCustomItemImages')]
            + body[body.index('HookAction hookPreShopSeqDecideYes'):])
    body = re.sub(r'\(ModContext\*, void\*( args)?, void\*( retval)?, void\*(?: userdata)?\)',
                  r'(void**\1, void*\2)', body)
    body = re.sub(r'mods:: *arg', 'arg', body)
    body = body.replace('HookAction ', 'bool ').replace('HOOK_CONTINUE', 'false').replace('HOOK_SKIP_ORIGINAL', 'true')
    # The original callback already checks mGoldenWolfOverrides before resolving the item.
    start = body.index('if (session::svc_mng.item->resolve_check(')
    end = body.index('fopAcM_SetParam(', start)
    body = body[:start] + 'itemId = dusk::rando::resolve(checkName.c_str(), itemId);\n            ' + body[end:]
    body = body.replace('drawFilledRect(', 'J2DFillBox(').replace('GXColor colorBlk', 'JUtility::TColor colorBlk')
    body = body.replace('getYesNoText(', 'ringYesNo(')
    for label, field in [('Dungeon Item Inventory', 'inventory'), ('Dungeon Item Additional Info', 'toggle'),
                         ('Quest Item Switch Toggle', 'quest')]:
        body = re.sub(r'getTextStr\("' + label + r' Text",[^;]+?\.c_str\(\)', 'ringText().' + field, body)
    (out / 'src/hooks.hpp').write_text('#pragma once\n#include "helpers/rando.h"\n', encoding='utf-8')
    (out / 'src/hooks.cpp').write_text(includes + _ring_text(src) + body + _dispatch(source) + '}\n', encoding='utf-8')
