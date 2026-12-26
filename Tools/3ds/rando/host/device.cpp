#include <bit>
#include "generator/randomizer.hpp"
#include "generator/seedgen/seed.hpp"
#include "src/randomizer_context.hpp"
#include "rando_storage.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <3ds.h>

namespace store = dusk::rando::storage;
using Config = randomizer::seedgen::config::Config;
void editSettings(Config&);
std::optional<Config> shareSeed(Config&, void (*)(const std::string&, const void*, size_t));
RandomizerContext WriteSeedData(randomizer::logic::world::World*);
store::Bytes packSeed(const RandomizerContext&);

// The solver runs before play, with no game arena, audio heap or GPU queues.
extern "C" {
u32 __stacksize__ = 2u << 20;
u32 __ctru_heap_size = 96u << 20;
u32 __ctru_linear_heap_size = 4u << 20;
}
PrintConsole topScreen{}, bottomScreen{};
static bool generating;
static std::filesystem::path dataPath;
std::filesystem::path RandomizerContext::GetSeedDataPath() const { return dataPath; }
unsigned seedEntropy() { return unsigned(svcGetSystemTick() ^ osGetTime()); }

namespace {
void present() {
    gfxFlushBuffers();
    gfxSwapBuffers();
    gspWaitForVBlank();
}
void top(const char* title) {
    consoleSelect(&topScreen);
    consoleClear();
    std::printf("\x1b[1;3H\x1b[36;1mDUSKLIGHT   /   %s\x1b[0m\n", title);
}
void bottom() {
    consoleSelect(&bottomScreen);
    consoleClear();
    std::printf("\x1b[2;2H");
}
void notice(const char* heading, const std::string& text) {
    top(heading);
    std::printf("\n\n  %.510s", text.c_str());
    bottom();
    std::printf("\x1b[33mA / B\x1b[0m   Back");
    present();
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown() & (KEY_A | KEY_B)) break;
        gspWaitForVBlank();
    }
}
void directory(const char* name) {
    if (mkdir(name, 0777) && errno != EEXIST) throw std::runtime_error("Cannot create randomizer folder");
}
void replaceFile(const std::string& target, const void* data, size_t size) {
    const auto temp = target + ".tmp", backup = target + ".bak";
    FILE* f = std::fopen(temp.c_str(), "wb");
    if (!f) throw std::runtime_error("Cannot write " + target);
    const bool ok = std::fwrite(data, 1, size, f) == size;
    if (std::fclose(f) != 0 || !ok) throw std::runtime_error("SD write failed: " + target);
    const bool hadFile = access(target.c_str(), F_OK) == 0;
    if (hadFile) {
        std::remove(backup.c_str());
        if (std::rename(target.c_str(), backup.c_str())) throw std::runtime_error("Cannot back up " + target);
    }
    if (std::rename(temp.c_str(), target.c_str())) {
        if (hadFile) std::rename(backup.c_str(), target.c_str());
        throw std::runtime_error("Cannot publish " + target);
    }
}
void saveConfig(Config& config) {
    const auto settings = YAML::Dump(config.SettingsToYaml());
    const auto preferences = YAML::Dump(config.PreferencesToYaml());
    replaceFile("settings.yaml", settings.data(), settings.size());
    replaceFile("preferences.yaml", preferences.data(), preferences.size());
}
void activate(const std::string& id) {
    store::Bytes check;
    if (!store::load(id, check)) throw std::runtime_error("Run data is missing or damaged");
    const auto line = id + '\n';
    replaceFile(store::active, line.data(), line.size());
    if (store::selected() != id) throw std::runtime_error("SD selection readback failed");
}
std::string generate(Config& config) {
    saveConfig(config);
    randomizer::Randomizer world(".");
    if (const auto error = world.Generate()) throw std::runtime_error(*error);
    if (world.GetConfig().GetSeed() != config.GetSeed()) throw std::runtime_error("Seed changed during generation");
    auto data = WriteSeedData(world.GetWorld());
    data.mHash = world.GetConfig().GetHash();
    auto bytes = packSeed(data);
    const auto id = store::identity(bytes);
    directory(id.c_str());
    dataPath = world.GetSeedOutputPath() / "seed.dat.tmp";
    if (auto error = data.WriteToFile()) throw std::runtime_error(*error);
    RandomizerContext check;
    if (const auto error = check.LoadFromHash(data.mHash)) throw std::runtime_error(*error);
    if (check.mSettings != data.mSettings || check.mTreasureChestOverrides != data.mTreasureChestOverrides ||
        check.mEntranceOverrides != data.mEntranceOverrides || check.mTextOverrides != data.mTextOverrides)
        throw std::runtime_error("Seed verification failed");
    const auto file = world.GetSeedOutputPath() / "seed.dat";
    if (std::rename(dataPath.c_str(), file.c_str())) {
        if (errno != EEXIST || std::remove(file.c_str()) || std::rename(dataPath.c_str(), file.c_str()))
            throw std::runtime_error("Cannot publish seed.dat");
    }
    replaceFile(store::path(id), bytes.data(), bytes.size());
    activate(id);
    return data.mHash;
}
struct Run { std::string id, name; };
std::vector<Run> library() {
    std::vector<Run> runs;
    DIR* dir = opendir(".");
    if (!dir) throw std::runtime_error("Cannot list saved seeds");
    while (auto* entry = readdir(dir)) {
        std::string id(entry->d_name);
        if (!store::validId(id)) continue;
        auto* f = std::fopen(store::path(id).c_str(), "rb");
        if (!f) continue;
        std::uint16_t n{};
        char label[64]{};
        const bool ok = std::fread(&n, sizeof(n), 1, f) == 1 && n && n < sizeof(label) &&
                        std::fread(label, 1, n, f) == n;
        std::fclose(f);
        if (ok && std::all_of(label, label + n, [](char c) { return c >= ' ' && c <= '~'; }))
            runs.push_back({id, label});
    }
    closedir(dir);
    std::ranges::sort(runs, {}, &Run::name);
    return runs;
}
void chooseRun() {
    auto runs = library();
    if (runs.empty()) return notice("SAVED RUNS", "Generate a seed first.");
    const auto active = store::selected();
    int pos = 0;
    bool redraw = true;
    while (aptMainLoop()) {
        if (redraw) {
            top("SAVED RUNS");
            const int start = pos / 20 * 20;
            for (int i = start; i < std::min(start + 20, int(runs.size())); ++i)
                std::printf("\x1b[%d;2H%s%c %-34.34s %.8s\x1b[0m", i - start + 4,
                            i == pos ? "\x1b[33;1m" : "", active == runs[i].id ? '*' : ' ',
                            runs[i].name.c_str(), runs[i].id.c_str());
            bottom();
            std::printf("* Current run\n\n  %s\n  %s\n\n  A  Use this run\n  B  Cancel", runs[pos].name.c_str(), runs[pos].id.c_str());
            present();
        }
        gspWaitForVBlank();
        hidScanInput();
        const u32 keys = hidKeysDown() | (hidKeysDownRepeat() & (KEY_UP | KEY_DOWN));
        redraw = keys != 0;
        if (keys & KEY_B) return;
        if (keys & KEY_A) {
            activate(runs[pos].id);
            return;
        }
        if (keys & (KEY_UP | KEY_DOWN)) pos = (pos + int(runs.size()) + (keys & KEY_UP ? -1 : 1)) % int(runs.size());
    }
}
void menu() {
    directory("sdmc:/3ds");
    directory("sdmc:/3ds/zeldatp");
    directory(store::root);
    if (chdir(store::root)) throw std::runtime_error("Cannot enter randomizer folder");
    Config config;
    config.LoadFromFile("settings.yaml", "preferences.yaml", true, false);
    hidSetRepeatParameters(21, 5);
    bool redraw = true;
    while (aptMainLoop()) {
        if (redraw) {
            top("SEED GENERATOR");
            std::printf("\x1b[4;3HSeed name\x1b[6;3H\x1b[33;1m%.44s\x1b[0m", config.GetSeed().c_str());
            auto& rules = config.GetSettings().GetMap();
            std::printf("\x1b[9;3HLogic     %s\x1b[11;3HShops     %s\x1b[13;3HDungeons  %s\x1b[15;3HPrologue  %s",
                        rules.at("Logic Rules").GetCurrentOption().c_str(), rules.at("Shop Items").GetCurrentOption().c_str(),
                        rules.at("Randomize Dungeon Entrances").GetCurrentOption().c_str(),
                        rules.at("Skip Prologue").GetCurrentOption() == "On" ? "Skip" : "Play");
            std::printf("\x1b[19;3H\x1b[36mSELECTED FOR PLAY\x1b[0m\x1b[21;3H");
            const auto active = store::selected();
            const auto runs = library();
            const auto it = std::ranges::find(runs, active, &Run::id);
            std::printf("%.45s", it == runs.end() ? "No seed selected" : it->name.c_str());
            std::printf("\x1b[23;3H\x1b[36mD-pad Right\x1b[0m   Share or import seed");
            std::printf("\x1b[25;3HOfficial generator 1.0.5  /  New 3DS");
            bottom();
            std::printf("\x1b[33;1mA\x1b[0m   Generate and select\n\n  X   Enter a seed name\n  Y   Random name\n\n  R   Randomizer settings\n  L   Saved runs\n\n  START   Exit\n\n\n  Open Twilight Princess 3D after\n  selecting a run. Each run has\n  its own save files.");
            present();
        }
        gspWaitForVBlank();
        hidScanInput();
        const auto keys = hidKeysDown();
        redraw = keys != 0;
        if (keys & KEY_START) break;
        try {
            if (keys & KEY_A) {
                generating = true;
                top("GENERATING");
                std::printf("\n  %.44s", config.GetSeed().c_str());
                bottom();
                std::printf("Please keep the SD card inserted.");
                present();
                const auto name = generate(config);
                generating = false;
                notice("RUN SELECTED", name + "\n\n  Launch Twilight Princess 3D to play.");
            } else if (keys & KEY_R) {
                editSettings(config);
                saveConfig(config);
            } else if (keys & KEY_L) {
                chooseRun();
            } else if (keys & KEY_DRIGHT) {
                if (auto imported = shareSeed(config, replaceFile)) {
                    saveConfig(*imported);
                    config = std::move(*imported);
                }
            } else if (keys & KEY_Y) {
                config.SetSeed(randomizer::seedgen::seed::GenerateSeed());
                saveConfig(config);
            } else if (keys & KEY_X) {
                SwkbdState keyboard;
                swkbdInit(&keyboard, SWKBD_TYPE_NORMAL, 2, 40);
                swkbdSetValidation(&keyboard, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
                swkbdSetHintText(&keyboard, "Seed name");
                swkbdSetInitialText(&keyboard, config.GetSeed().c_str());
                char value[161]{};
                if (swkbdInputText(&keyboard, value, sizeof(value)) == SWKBD_BUTTON_CONFIRM) {
                    config.SetSeed(value);
                    saveConfig(config);
                }
            }
        } catch (const std::exception& error) {
            generating = false;
            notice("GENERATION OR SD ERROR", error.what());
        }
    }
}
} // namespace

void seedProgress(const char* message) {
    if (!generating) return;
    consoleSelect(&topScreen);
    std::printf("\x1b[9;3H\x1b[36m%-44.44s\x1b[0m", message);
    gfxFlushBuffers();
    gfxSwapBuffers();
}

int main() {
    osSetSpeedupEnable(true);
    gfxInitDefault();
    consoleInit(GFX_TOP, &topScreen);
    consoleInit(GFX_BOTTOM, &bottomScreen);
    try {
        menu();
    } catch (const std::exception& error) {
        notice("STARTUP ERROR", error.what());
    }
    gfxExit();
}
