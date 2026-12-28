// direct::program (native/pica_direct.hpp) on a model of the PICA's code and
// descriptor memory: after any order of draws, the program that runs is whole.
// Input: "general words, descriptors, entry", "cases ..." as hex words
// (Tools/3ds/test_vertex_schedule.py writes them from the real binaries).
#undef NDEBUG
#include "../native/pica_direct.hpp"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <random>
#include <vector>
using namespace dusk::pica;
using direct::u32;

int main(int, char** argv) {
    std::ifstream in(argv[1]);
    in >> std::hex;
    const auto list = [&] {
        u32 count{};
        in >> count;
        std::vector<u32> out(count);
        for (auto& word : out) in >> word;
        assert(in);
        return out;
    };
    const auto general = list(), generalOperands = list(), entry = list(), cases = list(), operands = list(), starts = list();
    direct::SharedCode c{general.data(), cases.data(), operands.data(), u32(general.size()), u32(cases.size()),
                         u32(generalOperands.size()), u32(operands.size()), entry[0], u32(starts.size()), {}};
    for (u32 n = 0; n < starts.size(); ++n) c.starts[n] = starts[n];
    c.starts[starts.size()] = c.words;
    assert(c.words <= 512 && c.count == 7 && !starts[0]);
    for (u32 n = 0; n < c.generalOperands; ++n) assert(operands[n] == generalOperands[n]);

    std::mt19937 random(5);
    std::vector<u32> memory(512), table(128);
    u32 pc{};
    direct::CodeState state;
    std::size_t sent{}, whole{}, changes{};
    int before = -1;
    for (unsigned draw = 0; draw < 200000; ++draw) {
        if (draw % 1000 == 0) { // Citro3D binds: its code, its descriptors; the rest is anything.
            for (auto& word : memory) word = random();
            for (auto& word : table) word = random();
            std::copy(general.begin(), general.end(), memory.begin());
            std::copy(generalOperands.begin(), generalOperands.end(), table.begin());
            pc = entry[0];
            state = {};
            before = -1;
        }
        const int wanted = int(random() % (draw / 1000 % 2 ? 8 : 3)) - 1;
        u32 words[2048];
        direct::Span s{words, 2048, 0};
        assert(direct::program(s, c, wanted, state) && !s.overflow);
        u32 at{}, operand{};
        for (u32 n = 0; n < s.offset;) {
            const u32 header = words[n + 1], extra = header >> 20 & 0xff, reg = header & 0xffff;
            assert((header >> 16 & 15) == 15 && !(header >> 31));
            for (u32 i = 0; i <= extra; ++i) {
                const u32 value = i ? words[n + 1 + i] : words[n];
                switch (reg) {
                case 0x2cb: at = value; break;
                case 0x2cc: assert(at < 512); memory[at++] = value; break;
                case 0x2bf: assert(value == 1); break;
                case 0x2d5: operand = value; break;
                case 0x2d6: assert(operand < 128); table[operand++] = value; break;
                case 0x2ba: assert(value >> 16 == 0x7fff); pc = value & 0xffff; break;
                default: assert(!"another register");
                }
            }
            n += 2 + extra + (extra & 1);
        }
        assert(state.program == wanted);
        for (u32 n = 0; n < (wanted < 0 ? c.generalOperands : c.operandCount); ++n) assert(table[n] == operands[n]);
        if (wanted < 0) {
            assert(pc == entry[0] && std::equal(general.begin(), general.end(), memory.begin()));
        } else {
            assert(pc == 512 - c.words + starts[wanted]);
            for (u32 n = c.starts[wanted]; n < c.starts[wanted + 1]; ++n) assert(memory[512 - c.words + n] == cases[n]);
        }
        if (wanted != before) ++changes;
        if ((wanted < 0) != (before < 0)) whole += c.words;
        before = wanted;
        sent += s.offset;
    }
    // No room: nothing is taken as sent.
    for (u32 room = 0; room < 90; ++room) {
        u32 words[90];
        direct::Span s{words, room, 0};
        direct::CodeState now;
        assert(direct::program(s, c, 5, now) == !s.overflow && (!s.overflow || now == direct::CodeState{}));
    }
    std::printf("shared code: pass, %.0f words a change, %.0f when all of it went\n", double(sent) / changes, double(whole) / changes);
}
