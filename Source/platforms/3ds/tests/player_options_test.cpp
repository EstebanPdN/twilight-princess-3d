#include "../runtime/player_options.hpp"
#include "../../../include/helpers/gameplay_option.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>
namespace fs = std::filesystem;
using namespace dusk::native::prefs;
using namespace dusk::options;
static std::string bytes(const char* name) {
    std::ifstream f(name, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}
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
    fs::current_path(argv[1]);
    fs::create_directories(fs::path(path).parent_path());
    // No settings in 1.0. A gyro switch seeds the defaults once.
    assert(load(2,false,false) && !current.aim && current.unlocked);
    assert(!current.lockGyro);
    const std::string defaults = bytes(path);
    assert(!load(1,true,false) && !current.aim && current.shadows == 2);
    assert(save() && bytes(path) == defaults);
    const std::string old = "TP1 1 0 2 0 160 1 80 120 3 1 END\r\n";
    std::ofstream(path) << old;
    assert(!load(0,false,true) && current.shadows == 1 && current.volume == 160);
    assert(current.classic && !current.unlocked && !current.counter && current.mono && current.aim);
    assert(current.invert == 3 && current.gyro == 80 && current.stick == 120);
    assert(save() && bytes(path) == old);
    assert(!current.lockGyro);
    current.lockGyro=1;
    assert(save() && bytes(backup)==old);
    assert(!load(2,true,false) && current.lockGyro && current.aim && current.gyro == 80);
    assert(current.volume==160 && current.stick==120 && current.invert==3 && current.shadows==2);
    current.aim=0;
    assert(save() && !load(2,true,false) && !current.aim && current.lockGyro);
    const std::string valid = bytes(path);
    std::ofstream(path) << "TP2 1 0 2 0 160 1 80 120 3 0 2 END\n";
    Settings wrong;
    assert(!read(path,wrong));
    std::ofstream(path) << "TP2 1 0 2 0 160 1 80 120 3 0 END\n";
    assert(!read(path,wrong));
    assert(!load(2,true,false) && current.aim && current.lockGyro);
    current.lockGyro=0;
    assert(save() && !load(2,true,false) && !current.lockGyro);
    assert(valid.starts_with("TP2 ") && bytes(path).starts_with("TP1 "));
    std::ofstream(path) << old;
    assert(!load(0,false,true) && !current.lockGyro);
    current.volume = 170;
    assert(save() && bytes(backup) == old);
    assert(!load(2,true,false) && current.shadows == 2 && current.volume == 170);
    std::ofstream(path) << "TP1 partial";
    assert(!load(2,true,false) && current.volume == 160 && save() && bytes(path) == "TP1 partial");
    std::ofstream(backup) << "bad";
    std::ofstream(temp) << old;
    assert(!load(2,true,false) && current.volume == 160 && bytes(temp) == old);
    current.volume = 180;
    assert(save() && bytes(backup) == old);
    fs::remove(path);
    fs::create_directory(path);
    assert(!load(2,true,false) && current.volume == 160);
    current.volume = 190;
    assert(!save() && fs::is_directory(path) && bytes(backup) == old);
    fs::remove(path);
    fs::remove(backup);
    std::ofstream(path) << "TP1 1 0 1 0 80 1 90 130 3 0 END\n";
    assert(!load(2,true,false));
    assert(current.volume == 80 && current.invert == 3 && current.stick == 130 && !current.aim);
    for (auto value : current.gameplay) assert(value == 0);
    fs::remove(path);
    fs::remove(backup);
    fs::remove(temp);
    constexpr Option armor{armorSlot, {"A","A","A","A","A"}, {"0","1","2","3","4"}};
    armor.adjust(-1);
    assert(armor == 4 && current.valid());
    armor.adjust(1);
    assert(armor == 0);
    damage.adjust(-1);
    assert(damage == 3);
    damage.adjust(1);
    assert(damage == 0);
    toggle(63).adjust(-1);
    damage.adjust(1);
    assert(save());
    assert(bytes(path).starts_with("TP3 "));
    assert(!load(2,true,false) && toggle(63) && damage == 1 && !toggle(0));
    toggle(0).adjust(1);
    assert(save());
    std::string bad(64,'0');
    bad[63] = '2';
    std::ofstream(path) << "TP2 1 0 1 0 80 1 90 130 3 0 " << bad << " END\n";
    assert(!load(2,true,false) && !toggle(0) && toggle(63) && damage == 1);
    std::ofstream(path) << "TP2 1 0 1 0 80 1 90 130 3 0 1 END\n";
    Settings parsed;
    assert(read(path,parsed) && parsed.lockGyro == 1);
    for (auto value : parsed.gameplay) assert(value == 0);
    std::string flags(64,'0');
    flags[armorSlot] = '4';
    flags[multiplierSlot] = '3';
    flags[63] = '1';
    std::ofstream(path) << "TP2 1 0 1 0 80 1 90 130 3 0 " << flags << " END\n";
    assert(read(path,parsed) && !parsed.lockGyro && parsed.gameplay[armorSlot] == 4 &&
           parsed.gameplay[multiplierSlot] == 3 && parsed.gameplay[63] == 1);
    std::ofstream(path) << "TP3 1 0 1 0 80 1 90 130 3 0 1 " << flags << " END\n";
    assert(read(path,parsed) && parsed.lockGyro == 1 && parsed.gameplay[armorSlot] == 4);
    assert(parsed.gyroY == 90 && parsed.stickY == 130);
    assert(!load(2,true,false));
    const Settings legacy = current;
    current.gyroY = 395;
    current.stickY = 30;
    current.hudScale = 125;
    current.bloom = 2;
    current.mainMusic = 50;
    current.reverb = 1;
    current.mono = 2;
    current.touchTargeting = 2;
    current.enhancedMapMenus = 1;
    current.firstPersonButton = 5;
    current.cycleBinding(current.mapButton,-1); // down blocks the wheel; up is already taken
    assert(current.mapButton == 4);
    const Settings tuned = current;
    assert(save() && bytes(path).starts_with("TP4 "));
    assert(!load(0,false,false) && current == tuned);
    assert(mix == (80u | 512u | 1024u));
    assert(current.axis(119,1) == -149 && current.axis(119,2) == -49);
    assert(current.hudFactor() == 1.25f);
    current.removeBars = 2;
    assert(current.hideBars(false) && !current.hideBars(true));
    current.removeBars = 3;
    assert(!current.hideBars(false) && current.hideBars(true));
    current.hudScale = 124;
    assert(!save() && read(path,parsed) && parsed == tuned);
    current = tuned;
    current.midnaButton = current.mapButton;
    assert(!save());
    current = legacy;
    assert(save() && bytes(path).starts_with("TP3 "));
    std::string damaged = bytes(backup);
    damaged.erase(damaged.size()-6,2);
    std::ofstream(path) << damaged;
    assert(!read(path,parsed) && !load(2,true,false) && current == tuned);
    fs::remove(backup);
    std::ofstream(path) << "TP1 1 0 1 0 80 1 90 130 3 0 END\nextra";
    assert(!read(path,current));
    std::ofstream(path) << "TP2 future";
    assert(!load(2,true,false) && save() && bytes(path) == "TP2 future");
    current.volume = 201;
    assert(!save() && bytes(path) == "TP2 future");

    // A pending mode change must not mix save cards or relax restrictions.
    current = {};
    current.noActorDistanceCull = current.autoSave = 1;
    current.gyroY = 285;
    current.firstPersonButton = 1;
    for (unsigned i : {2u,12u,13u,14u,15u,26u,27u,28u,33u,36u,38u,39u,40u,53u,55u,56u,57u,58u,59u,60u})
        toggle(i).adjust(1);
    toggle(speedrunSlot).adjust(1);
    assert(save() && !speedrunActive && damage == 1);
    assert(!load(2,true,false) && speedrunActive && toggle(60) && !longDrawRange());
    assert(current.autoSave && current.gyroY == 285 && current.firstPersonButton == 1);
    applyShadowGuard(true);
    assert(current.shadows == 1);
    toggle(speedrunSlot).adjust(1);
    for (unsigned i = 0; i < gameplaySlots; ++i) {
        if (!current.gameplay[i] || i == 60) continue;
        assert(!toggle(i));
        toggle(i).adjust(1);
        assert(current.gameplay[i] == 1);
    }
    assert(save() && speedrunActive && !toggle(55));
    assert(!load(2,true,false) && !speedrunActive && damage == 1 && toggle(55));
    assert(current.shadows == 2 && longDrawRange() && current.autoSave && current.gyroY == 285);
}
