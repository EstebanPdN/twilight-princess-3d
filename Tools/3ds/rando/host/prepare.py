"""Select the standalone generator and mod's seed codec in a private build tree."""
from pathlib import Path
import sys


def section(text, start, end):
    pos = text.index(start)
    return text[pos:text.index(end, pos)]


def prepare(tree, sdk):
    build = tree / 'CMakeLists.txt'
    upstream = build.read_text()
    build.write_text(section(upstream, '# Generator dependencies', 'set(RANDOMIZER_SOURCES') +
                     section(upstream, '# Embed the generator', '# Versioning') + '''
add_executable(dusk_seed ${RANDOMIZER_GENERATOR_SOURCES})
target_link_libraries(dusk_seed PRIVATE yaml-cpp::yaml-cpp base64pp fmt::fmt randomizer_embeds)
''')

    # The three-word hash excludes the generator version. Never overwrite a
    # previous release's seed.dat and logs when regenerating the same request.
    generator = tree / 'generator/randomizer.cpp'
    source = generator.read_text()
    folder = ' / "seeds" / this->_config.GetHash()'
    if source.count(folder) != 1:
        raise ValueError('Unexpected generator seed output path')
    generator.write_text(source.replace(folder, ' / "seeds" / "v" RANDOMIZER_VERSION / this->_config.GetHash()'))

    # Pull just the on-disc record declarations, using the SDK's real big-endian
    # scalar/vector wrappers, not the actor manager and its game dependencies.
    actor = (sdk / 'include/f_op/f_op_actor_mng.h').read_text()
    stage = (sdk / 'include/d/d_stage.h').read_text()
    tools = (tree / 'src/tools.cpp').read_text()
    context = (tree / 'src/randomizer_context.cpp').read_text()
    writer = '''#include <bit>
#include <cstring>
#include <fmt/format.h>
#include <mods/items.h>
#include "randomizer_context.hpp"
#include "stages.h"
#include "global.h"
#include "SSystem/SComponent/c_xyz.h"
#include "helpers/endian_ssystem.h"
'''
    writer += section(actor, 'struct fopAcM_prmBase_class {', 'struct fopAcM_prm_class {')
    writer += section(stage, 'struct stage_tgsc_data_class {', 'STATIC_ASSERT(sizeof(stage_tgsc_data_class)')
    writer += '''static_assert(sizeof(stage_tgsc_data_class) == 36);
static_assert(offsetof(stage_tgsc_data_class, scale) == RandomizerContext::ACTR_CRC_SIZE);
'''
    writer += section(context, '#include "../generator/utility/crc32.hpp"', '#include "d/actor/').replace(
        '#include <mods/svc/log.hpp>', '')
    # Host generation always supplies a stage; there is no current game scene.
    writer += section(tools, 'int getStageID(', 'bool playerIsOnTitleScreen(').replace(
        section(tools, '        // If stage is NULL', 'if (strcmp(stage,'), '        ')
    writer += section(tools, 'std::string nameLookupOverride(', 'bool isLocationObtained(')
    writer += section(context, 'namespace {', '    UiToastDesc desc').replace(
        'mods::log::error(', 'fmt::println(stderr, ')
    writer += '    return std::nullopt;\n}\n'
    writer += section(context, 'int RandomizerContext::SettingToEnum(', 'RandomizerState g_randomizerState;')
    writer += section(context, 'std::vector<u8> HexToBytes(', 'int randomizer_getItemAtLocation(')
    writer += section(context, 'u32 getStageObjCRC32(', 'static void DeleteFailedGenerationFiles(')
    (tree / 'src/writer.cpp').write_text(writer)


if __name__ == '__main__':
    prepare(Path(sys.argv[1]), Path(sys.argv[2]))
