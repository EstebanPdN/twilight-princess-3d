#include "../../../include/helpers/gameplay_option.h"
#include "../../../include/helpers/options/enableMirrorMode.h"
#include <cassert>
#include <filesystem>
#include <fstream>

using namespace dusk::native::prefs;
using namespace dusk::options;

constexpr Option toggle(unsigned slot) {
    return {slot, {"Test", "Test", "Test", "Test", "Test"}};
}
constexpr Option damage{multiplierSlot, {"D", "D", "D", "D", "D"}, {"1x", "2x", "3x", "4x"}};
constexpr Pages<7> menu(std::array{toggle(63), toggle(20), toggle(0), damage, toggle(10), toggle(2), toggle(3)});
static_assert(menu.valid() && menu.count() == 3 && menu.gamePages() == 2);
static_assert(menu.size(0) == 5 && menu.size(1) == 1 && menu.size(2) == 1);
static_assert(menu.rows[menu.start(1)].slot == multiplierSlot && menu.rows[menu.start(2)].slot == 63);
static_assert(!Pages<2>(std::array{toggle(1),toggle(1)}).valid());
static_assert(Pages<0>(std::array<Option,0>{}).count() == 0);
static_assert(Pages<1>(std::array{toggle(40)}).cheat(0));

int main(int argc, char** argv) {
    assert(argc == 2);
    std::filesystem::current_path(argv[1]);
    std::filesystem::create_directories("sdmc:/3ds/zeldatp");
    std::ofstream(path) << "TP1 1 0 1 0 80 1 90 130 3 0 END\n";
    assert(!load(2,true,false));
    assert(current.volume == 80 && current.invert == 3 && current.stick == 130 && !current.aim);
    for (auto value : current.gameplay) assert(value == 0);
    constexpr Option armor{armorSlot, {"A","A","A","A","A"}, {"0","1","2","3","4"}};
    armor.adjust(-1);
    assert(armor == 4 && current.valid());
    armor.adjust(1);
    assert(armor == 0);
    damage.adjust(-1);
    assert(damage == 3);
    damage.adjust(1);
    assert(damage == 0);
    enableMirrorMode.adjust(1);
    toggle(63).adjust(-1);
    damage.adjust(1);
    assert(save());
    assert(!load(2,true,false) && toggle(63) && damage == 1 && !toggle(0));
    assert(enableMirrorMode && (mix.load() & mirrorPan));
    enableMirrorMode.adjust(-1);
    publishAudio();
    assert(!enableMirrorMode && !(mix.load() & mirrorPan));
    toggle(0).adjust(1);
    assert(save());
    std::string bad(64,'0');
    bad[63] = '2';
    std::ofstream(path) << "TP2 1 0 1 0 80 1 90 130 3 0 " << bad << " END\n";
    assert(!load(2,true,false) && !toggle(0) && toggle(63) && damage == 1);
    std::ofstream(path) << "TP2 1 0 1 0 80 1 90 130 3 0 1 END\n";
    assert(!read(path,current));
    std::ofstream(path) << "TP1 1 0 1 0 80 1 90 130 3 0 END\nextra";
    assert(!read(path,current));
}
