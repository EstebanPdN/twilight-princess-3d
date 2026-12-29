#include "../runtime/item_bindings.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <utility>

// Run in an isolated directory supplied by the host test runner.
int main(int argc, char** argv) {
    using namespace dusk::companion::bindings;
    assert(argc == 2);
    std::filesystem::current_path(argv[1]);
    const unsigned id = owner("Player", "Horse");
    const File first('P',0,id,"."), second('P',1,id,"."), usa('E',0,id,".");
    Pair p, found;
    assert(!first.load(found));
    Button buttons[4] = {{4,15}, {6}, {}, {8}};
    move(buttons, 2, {6}, false); // ZL takes Y; Y was swapped with empty I.
    assert(buttons[1] == Button{} && buttons[2] == Button{6});
    move(buttons, 3, {6}, false); // ZR takes I.
    assert(buttons[2] == Button{8} && buttons[3] == Button{6});
    move(buttons, 0, {8}, false); // X sends its whole combo to I.
    assert(buttons[0] == Button{8} && (buttons[2] == Button{4,15}));
    move(buttons, 3, {15}, false); // Claiming a mix cannot leave a duplicate.
    assert(buttons[2] == Button{6} && buttons[3] == Button{15});
    buttons[0] = {4};
    move(buttons, 0, {15,4}, false); // R combines the bow, not a swap into II.
    assert(buttons[3] == Button{} && (buttons[0] == Button{15,4}));
    buttons[1] = {21};
    move(buttons, 1, {6}, true); // A displaced trade item cannot go on I.
    assert(buttons[1] == Button{6} && buttons[2] == Button{});
    move(buttons, 0, {6}, false);
    assert((buttons[1] == Button{15,4}));
    buttons[2] = {8};
    move(buttons, 2, {15,4}, false); // Restore I over X/Y from an older manual save.
    move(buttons, 3, {6}, false);
    assert(buttons[0] == Button{} && buttons[1] == Button{8});
    assert((buttons[2] == Button{15,4}) && buttons[3] == Button{6});
    const Pair wheel{{buttons[2], buttons[3]}};
    assert(first.save(wheel) && first.load(found) && found == wheel);
    p.button[0] = {1};
    p.button[1] = {4,15};
    assert(first.save(p) && first.load(found) && found == p);
    assert(!second.load(found) && !usa.load(found));
    assert(!File('P',0,owner("Other","Horse"),".").load(found));
    assert(!File('P',3,id,".").save(p));
    Pair wrong = p;
    wrong.button[0].slot = 24;
    assert(!first.save(wrong));
    wrong.button[0].slot = 15;
    assert(!first.save(wrong));
    wrong.button[0] = {empty,3};
    assert(!first.save(wrong));
    Pair swapped = p;
    std::swap(swapped.button[0],swapped.button[1]);
    assert(first.save(swapped) && first.load(found) && found == swapped);
    assert(second.save(p) && usa.save(swapped));
    std::ofstream(first.path) << "TPB1 truncated";
    assert(first.load(found) && found == p);
    assert(first.save({}) && first.load(found) && found == Pair{});
    assert(second.load(found) && found == p);
    assert(usa.load(found) && found == swapped);
    std::filesystem::remove(first.path);
    std::filesystem::remove(first.backup);
    std::filesystem::rename(second.path,second.temp);
    std::ofstream(second.backup) << "partial";
    assert(second.load(found) && found == p);
    assert(second.save(swapped) && second.read(second.backup,found) && found == p);
    std::filesystem::remove(second.backup);
    std::filesystem::remove(second.path);
    std::filesystem::create_directory(second.path);
    assert(!second.save(p) && std::filesystem::is_directory(second.path));
    std::filesystem::remove(second.path);
    std::filesystem::remove(usa.path);
}
