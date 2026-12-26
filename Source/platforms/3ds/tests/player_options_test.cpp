#include "../runtime/player_options.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>
namespace fs = std::filesystem;
using namespace dusk::native::prefs;
static std::string bytes(const char* name) {
    std::ifstream f(name, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}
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
    std::ofstream(path) << "TP2 future";
    assert(!load(2,true,false) && save() && bytes(path) == "TP2 future");
    current.volume = 201;
    assert(!save() && bytes(path) == "TP2 future");
}
