"""Use the pinned randomizer's item dispatch, progression, flags and stage tables on 3DS."""


def generate(src, out):
    src = src / 'src'
    out = out / 'src'

    # The host runs the world/YAML logic. The game still needs the original
    # stage, inventory, flag, and generator-to-item-service name lookups.
    header = (src / 'tools.h').read_text()
    (out / 'tools.h').write_text(
        header[:header.index('#include "../generator/')]
        + header[header.index('#include "SSystem/'):header.index('namespace randomizer::logic')]
        + header[header.index('bool playerIsInRoomStage'):header.index('/*\n * Reads the current player')]
        + header[header.index('// Used to get a stage'):header.index('void saveAncientDocumentNum')]
        + header[header.index('bool tracker_isEventBit'):header.index('const char* getYesNoText')]
    )

    tools = (src / 'tools.cpp').read_text()
    tools = (
        '#include "tools.h"\n#include <mods/items.h>\n#include "f_pc/f_pc_name.h"\n'
        + tools[tools.index('#include "d/actor/'):tools.index('#include "session.hpp"')]
        + '#include "stages.h"\n\n'
        + tools[tools.index('bool playerIsInRoomStage'):tools.index('bool isTempleBigKeyFound')]
        + tools[tools.index('// overriding location names'):tools.index('bool isLocationObtained')]
        + tools[tools.index('int getStageSaveId(int'):tools.index('constexpr const char* skyCharacterBlobName')]
        + tools[tools.index('u8 getAncientDocumentNum()'):tools.index('const char* getYesNoText')]
    )
    tools = tools.replace('fopAcM_create(539,', 'fopAcM_create(fpcNm_Obj_LifeContainer_e,')
    tools = tools.replace('            mods::log::warn("Failed to find Save Id for ID: {}" , id);\n', '')
    # Sky characters are rewards, not the locations checked. Store their count in
    # a spare item-record byte (player +0xF5), zeroed by init and saved per slot.
    tools = tools.replace('g_skyCharacters', 'dComIfGs_getSaveData()->getPlayer().getItemRecord().unk5[0]')
    (out / 'tools.cpp').write_text(tools)

    # The native game already exposes writable item tables. Validate all three
    # copy sizes when compiling against its headers, before applying overrides.
    item = (src / 'item.cpp').read_text()
    checks = ''.join(
        f'static_assert(sizeof({name}_randomizer) == sizeof(dItem_data::{name}));\n'
        for name in ('item_resource', 'field_item_res', 'item_info')
    )
    tables = item.index('static dItem_itemResource s_vanilla_item_resource')
    (out / 'item.cpp').write_text('#include <cstring>\n' + item[:tables] + checks + item[tables:])
