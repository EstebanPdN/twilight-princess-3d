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
    # devkitARM has no /dev/urandom. This only supplies new names and the
    # pre-seeding entropy; the official CRC + MT world RNG remains unchanged.
    for name in ('seedgen/config.cpp', 'seedgen/seed.cpp', 'utility/random.cpp'):
        path = root / 'generator' / name
        text = path.read_text().replace('std::random_device {}()', 'seedEntropy()')
        text = text.replace('std::random_device rd;\n        std::mt19937 engine(rd());',
                            'std::mt19937 engine(seedEntropy());')
        path.write_text('extern unsigned seedEntropy();\n' + text)
    adapt('seedgen/settings.cpp', ('int maxCount = maxRef;', None, 'int32_t maxCount = maxRef;'))
    # The mod writes this field but the standalone config reader skips it.
    adapt('seedgen/config.cpp', ('            else if (settingName == PLANDOMIZER)', None,
          '            else if (settingName == GENERATE_SPOILER_LOG)\n'
          '                _isGeneratingSpoilerLog = settingNode.second.as<bool>();\n'
          '            else if (settingName == PLANDOMIZER)'))
    adapt('seedgen/config.hpp', ('        bool IsGeneratingSpoilerLog()', None,
          '        void SetGeneratingSpoilerLog(bool on) { _isGeneratingSpoilerLog = on; }\n'
          '        bool IsGeneratingSpoilerLog()'))


if __name__ == '__main__':
    prepare(Path(sys.argv[1]))
