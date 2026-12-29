"""Platform glue for the single-threaded 3DS generator, in the private export only."""
from pathlib import Path
import sys


def prepare(root):
    def adapt(name, *edits):
        path = root / 'generator' / name
        text = path.read_text()
        for start, stop, new in edits:
            first = text.index(start)
            last = text.index(stop, first) if stop else first + len(start)
            text = text[:first] + new + text[last:]
        path.write_text(text)

    # The only use of the desktop mod service in the generator is producing
    # this 9-byte, big-endian BMG text tag. Its 64-bit DLL ABI is unavailable.
    adapt('utility/text.cpp', ('#include <mods/svc/flow.hpp>', None, ''),
          ('    const auto message =', '\n}', '''    std::string tag("\\x1a\\x09\\xff\\0\\0", 5);
    for (int bit = 24; bit >= 0; bit -= 8) tag.push_back(char(rgba >> bit));
    return tag;'''),
          ('        // Use a mutex here', '        // If database is empty', ''))
    adapt('utility/time.cpp', ('#if __has_include(<format>)', '#include <sstream>', ''),
          ('        static std::mutex localtimeMut;', '        return std::ctime', ''),
          ('#endif\nnamespace randomizer::utility::time', None, 'namespace randomizer::utility::time'))
    adapt('utility/platform.cpp', ('static std::mutex printMut;', None, ''),
          ('        std::unique_lock<std::mutex> lock(printMut);', '    bool Init()',
           '        seedProgress(str.c_str());\n    }\n\n'),
          ('#include <thread>', None, 'extern void seedProgress(const char*);'))
    adapt('utility/progress.hpp', ('#define UPDATE_PROGRESS_PERCENT(value)\n', None,
          'extern void seedPercent(unsigned);\n'
          '#define UPDATE_PROGRESS_PERCENT(value) ::seedPercent(unsigned(value));\n'))
    # devkitARM has no /dev/urandom. This only supplies new names and the
    # pre-seeding entropy; the official CRC + MT world RNG remains unchanged.
    for name in ('seedgen/config.cpp', 'seedgen/seed.cpp', 'utility/random.cpp'):
        path = root / 'generator' / name
        text = path.read_text().replace('std::random_device {}()', 'seedEntropy()')
        text = text.replace('std::random_device rd;\n        std::mt19937 engine(rd());',
                            'std::mt19937 engine(seedEntropy());')
        path.write_text('extern unsigned seedEntropy();\n' + text)
    adapt('seedgen/settings.cpp', ('int maxCount = maxRef;', None, 'int32_t maxCount = maxRef;'))
    # v1.0.5 writes this field but the standalone config reader skips it.
    adapt('seedgen/config.cpp', ('            else if (settingName == PLANDOMIZER)', None,
          '            else if (settingName == GENERATE_SPOILER_LOG)\n'
          '                _isGeneratingSpoilerLog = settingNode.second.as<bool>();\n'
          '            else if (settingName == PLANDOMIZER)'))
    adapt('seedgen/config.hpp', ('        bool IsGeneratingSpoilerLog()', None,
          '        void SetGeneratingSpoilerLog(bool on) { _isGeneratingSpoilerLog = on; }\n'
          '        bool IsGeneratingSpoilerLog()'))
    # The integrated generator reports exceptions through the in-game menu;
    # the standalone console tool must not print into a game framebuffer.
    adapt('randomizer.cpp',
          ('            std::cout << "============================================================" << std::endl;\n'
           '            std::cout << "The following exception occurred: " << e.what() << std::endl;\n', None, ''))
    # WriteSeedData's function-local tables would also outlive the worker in
    # its borrowed pool; they are only used once per generated seed.
    for name in ('src/randomizer_context.cpp', 'src/writer.cpp'):
        context = (root / name).read_text()
        for declaration in ('static const std::map<std::string, RandomizerContext::EntranceOverride> defaultReturnPlaces =',
                            'static const std::vector<std::pair<std::vector<int>, std::string>> defaultPlaceOverrides'):
            if declaration in context:
                context = context.replace(declaration, declaration.replace('static const ', 'const ', 1))
        (root / name).write_text(context)

    # These three function-local maps would otherwise keep their nodes in the
    # temporary generator pool after the worker returns. Construct them in
    # the call that uses them instead.
    text = (root / 'generator/utility/text.cpp').read_text()
    for declaration in ('static std::unordered_map<uint32_t, char> twoByteMap',
                        'static std::unordered_map<uint32_t, char> threeByteMap',
                        'const static std::unordered_map<Text::Color, std::string> colorStrings'):
        if declaration not in text:
            raise ValueError('Missing text.cpp map: ' + declaration)
    text = text.replace('static std::unordered_map<uint32_t, char> twoByteMap', 'std::unordered_map<uint32_t, char> twoByteMap')
    text = text.replace('static std::unordered_map<uint32_t, char> threeByteMap', 'std::unordered_map<uint32_t, char> threeByteMap')
    text = text.replace('const static std::unordered_map<Text::Color, std::string> colorStrings', 'const std::unordered_map<Text::Color, std::string> colorStrings')
    (root / 'generator/utility/text.cpp').write_text(text)


if __name__ == '__main__':
    prepare(Path(sys.argv[1]))
