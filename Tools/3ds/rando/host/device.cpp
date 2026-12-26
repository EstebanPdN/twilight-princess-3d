#include <bit>
#include "generator/randomizer.hpp"
#include "generator/logic/item_pool.hpp"
#include "generator/seedgen/seed.hpp"
#include "src/randomizer_context.hpp"
#include "rando_storage.hpp"
#include "rando_logic.hpp"

namespace dusk::rando::logic {
std::vector<Word> compile(randomizer::logic::world::World&);
}
#include <algorithm>
#include <cerrno>
#include <ctime>
#include <fstream>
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

#ifndef DUSK_RANDO_INTEGRATED
// The solver runs before play, with no game arena, audio heap or GPU queues.
extern "C" {
u32 __stacksize__ = 2u << 20;
u32 __ctru_heap_size = 96u << 20;
u32 __ctru_linear_heap_size = 4u << 20;
}
#endif
PrintConsole topScreen{}, bottomScreen{};
static bool generating;
bool seedRace = false;
static std::filesystem::path dataPath;
std::filesystem::path RandomizerContext::GetSeedDataPath() const { return dataPath; }
unsigned seedEntropy() { return unsigned(svcGetSystemTick() ^ osGetTime()); }
void seedPercent(unsigned percent) {
    if (!generating) return;
    consoleSelect(&topScreen);
    std::printf("\x1b[12;3H\x1b[33;1m%3u%%\x1b[0m  [", percent);
    for (unsigned i = 0; i < 32; ++i) std::putchar(i < percent * 32 / 100 ? '=' : ' ');
    std::printf("]");
    gfxFlushBuffers();
    gfxSwapBuffers();
}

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
// Freeze each guide beside its run. The three-word display name alone is
// not unique, and a later generation can replace the desktop-format log.
void saveGuide(const std::filesystem::path& path, const std::string& id) {
    std::ifstream log(path);
    if (!log) throw std::runtime_error("Cannot open generated spoiler log");
    std::string line, hints, spoilers;
    std::string* output = nullptr;
    while (std::getline(log, line)) {
        if (line.starts_with("# Settings")) break;
        if (line.starts_with("All Starting Items:")) output = &spoilers;
        if (line.starts_with("Hints:")) output = &hints;
        if (!output) continue;
        std::string clean;
        bool markup = false;
        for (char c : line) {
            if (c == '<') markup = true;
            else if (markup) markup = c != '>';
            else if (c >= ' ' && c <= '~' && (c != ' ' || (!clean.empty() && clean.back() != ' ')))
                clean += c;
        }
        if (clean.ends_with(" |-")) clean.resize(clean.size() - 3);
        for (size_t pos = 0; pos < clean.size();) {
            size_t end = std::min(clean.size(), pos + 45);
            if (end < clean.size()) {
                const auto word = clean.rfind(' ', end);
                if (word != clean.npos && word > pos) end = word;
            }
            output->append(clean, pos, end - pos);
            *output += '\n';
            pos = end + (end < clean.size() && clean[end] == ' ');
        }
    }
    if (log.bad() || spoilers.empty()) throw std::runtime_error("Incomplete spoiler log");
    replaceFile(id + "/hints.txt", hints.data(), hints.size());
    replaceFile(id + "/spoilers.txt", spoilers.data(), spoilers.size());
}

std::string generate(Config& config) {
    saveConfig(config);
    randomizer::Randomizer world(".");
    if (const auto error = world.Generate()) throw std::runtime_error(*error);
    if (world.GetConfig().GetSeed() != config.GetSeed()) throw std::runtime_error("Seed changed during generation");
    seedPercent(93);
    auto data = WriteSeedData(world.GetWorld());
    data.mHash = world.GetConfig().GetHash();
    auto bytes = packSeed(data);
    if (seedRace) bytes.at(1) |= store::raceBit >> 8;
    const auto id = store::identity(bytes);
    directory(id.c_str());
    if (seedRace) {
        // No clear-text seed export, spoiler, anti-spoiler or history snapshot.
        replaceFile(store::path(id), bytes.data(), bytes.size());
        activate(id);
        seedPercent(100);
        return data.mHash;
    }
    dataPath = world.GetSeedOutputPath() / "seed.dat.tmp";
    if (auto error = data.WriteToFile()) throw std::runtime_error(*error);
    seedPercent(96);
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
    if (world.GetConfig().IsGeneratingSpoilerLog())
        saveGuide(world.GetSeedOutputPath() / (data.mHash + " Spoiler Log.txt"), id);
    const auto logic = dusk::rando::logic::compile(*world.GetWorld());
    if (!logic.empty()) replaceFile(id + "/logic.bin", logic.data(), logic.size() * sizeof(logic.front()));
    // Keep the request, not the current menu values or the most recent hash.
    const auto snapshot = YAML::Dump(config.SettingsToYaml());
    replaceFile(id + "/settings.yaml", snapshot.data(), snapshot.size());
    replaceFile(store::path(id), bytes.data(), bytes.size());
    activate(id);
    seedPercent(100);
    return data.mHash;
}
struct Run { std::string id, name; std::time_t created; bool race; };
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
        const bool header = std::fread(&n, sizeof(n), 1, f) == 1;
        const bool race = (n & store::raceBit) != 0;
        n &= ~store::raceBit;
        const bool ok = header && n && n < sizeof(label) && std::fread(label, 1, n, f) == n;
        std::fclose(f);
        struct stat info{};
        if (ok && std::all_of(label, label + n, [](char c) { return c >= ' ' && c <= '~'; }) &&
            stat(store::path(id).c_str(), &info) == 0)
            runs.push_back({id, race ? std::string("Race: ") + label : label, info.st_mtime, race});
    }
    closedir(dir);
    std::ranges::sort(runs, [](const Run& a, const Run& b) {
        return a.created != b.created ? a.created > b.created : a.id < b.id;
    });
    return runs;
}
constexpr const char* presets[] = {"Standard", "Quick start", "Shops and dungeons", "Wide item pool"};

bool profileName(std::string_view name) {
    return !name.empty() && name.size() <= 28 && name.front() != ' ' && name.back() != ' ' &&
           name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-") == name.npos;
}

void profiles(Config& config) {
    directory("profiles");
    std::vector<std::string> names;
    DIR* dir = opendir("profiles");
    if (!dir) throw std::runtime_error("Cannot read profiles");
    while (auto* entry = readdir(dir)) {
        std::string_view file(entry->d_name);
        if (!file.ends_with(".yaml")) continue;
        file.remove_suffix(5);
        if (profileName(file)) names.emplace_back(file);
    }
    closedir(dir);
    std::ranges::sort(names);

    constexpr int builtins = std::size(presets);
    int pos = 0;
    bool redraw = true;
    while (aptMainLoop()) {
        const bool custom = pos >= builtins;
        const int total = builtins + int(names.size());
        if (redraw) {
            top("SETTINGS PROFILES");
            const int first = pos / 18 * 18;
            for (int i = first; i < std::min(total, first + 18); ++i) {
                std::printf("\x1b[%d;3H%s%c %-8s %s\x1b[0m", i - first + 4,
                            i == pos ? "\x1b[33;1m" : "", i == pos ? '>' : ' ',
                            i < builtins ? "Preset" : "Custom",
                            i < builtins ? presets[i] : names[i - builtins].c_str());
            }
            std::printf("\x1b[24;3HUp/Down: choose      %d / %d", pos + 1, total);
            bottom();
            constexpr const char* details[] = {
                "Official default rules",
                "Skip prologue; open castle barrier",
                "Quick start + shuffled shops and\n  dungeon entrances",
                "Quick start + NPCs, shops, bugs,\n  skills and sky characters",
            };
            std::printf("%s\n\n  A  Apply all settings\n  X  Save current as new profile\n  Y  Equip starting items only\n  B  Cancel\n\n  Your seed name and selected run\n  will not change.",
                        custom ? "Saved rules, inventory and exclusions" : details[pos]);
            present();
            redraw = false;
        }
        gspWaitForVBlank();
        hidScanInput();
        const auto keys = hidKeysDown() | (hidKeysDownRepeat() & (KEY_UP | KEY_DOWN));
        if (!keys) continue;
        redraw = true;
        if (keys & KEY_B) return;
        if (keys & KEY_X) {
            SwkbdState keyboard;
            swkbdInit(&keyboard, SWKBD_TYPE_NORMAL, 2, 28);
            swkbdSetHintText(&keyboard, "New profile name");
            char name[113]{};
            if (swkbdInputText(&keyboard, name, sizeof(name)) != SWKBD_BUTTON_CONFIRM) continue;
            if (!profileName(name)) {
                notice("PROFILE NAME", "Use letters, numbers, spaces, - or _.\n  No leading or trailing spaces.");
                continue;
            }
            const auto path = std::string("profiles/") + name + ".yaml";
            if (access(path.c_str(), F_OK) == 0) {
                notice("NAME IN USE", "Choose a new profile name.");
                continue;
            }
            auto settings = config.SettingsToYaml();
            settings["Seed"] = "";
            const auto text = YAML::Dump(settings);
            replaceFile(path, text.data(), text.size());
            names.emplace_back(name);
            pos = total;
        } else if (keys & (KEY_A | KEY_Y)) {
            Config next;
            if (custom) {
                next.LoadFromFile("profiles/" + names[pos - builtins] + ".yaml", "preferences.yaml", false, false);
                if (next.IsUsingPlandomizer()) throw std::runtime_error("Unsupported plandomizer profile");
            } else {
                auto& rules = next.GetSettings().GetMap();
                if (pos != 0) {
                    rules.at("Skip Prologue").SetCurrentOption("On");
                    rules.at("Hyrule Barrier Requirements").SetCurrentOption("Open");
                }
                if (pos == 2) {
                    rules.at("Shop Items").SetCurrentOption("On");
                    rules.at("Randomize Dungeon Entrances").SetCurrentOption("On");
                }
                if (pos == 3) {
                    for (auto name : {"Gifts From NPCs", "Shop Items", "Golden Bugs", "Hidden Skills", "Sky Characters"})
                        rules.at(name).SetCurrentOption("On");
                }
            }
            if (keys & KEY_Y) {
                const auto& limits = randomizer::logic::item_pool::GetValidStartingInventoryItems();
                const auto& items = next.GetSettings().GetStartingInventory();
                for (const auto& [name, count] : items) {
                    if (!limits.contains(name) || count < 1 || count > limits.at(name))
                        throw std::runtime_error("Invalid equipment in profile: " + name);
                }
                const auto count = items.size();
                Config equipped = config;
                equipped.GetSettings().GetModifiableStartingInventory() = items;
                saveConfig(equipped);
                config = std::move(equipped);
                notice("EQUIPMENT APPLIED", std::to_string(count) + " starting item types.\n  Other settings unchanged.");
                return;
            }
            next.SetSeed(config.GetSeed());
            saveConfig(next);
            config = std::move(next);
            return;
        } else if (keys & (KEY_UP | KEY_DOWN)) {
            pos = (pos + total + (keys & KEY_UP ? -1 : 1)) % total;
        }
    }
}

void inspectRun(const Run& run) {
    if (run.race) return notice("RACE RUN", "Settings inspection is locked.");
    std::ifstream input(run.id + "/settings.yaml");
    if (!input) return notice("NO SNAPSHOT", "Older run. No settings were recorded.");
    std::vector<std::string> lines;
    std::string row;
    while (std::getline(input, row) && lines.size() < 4096) {
        for (char& ch : row) if (ch < ' ' || ch > '~') ch = '?';
        while (row.size() > 46) {
            lines.push_back(row.substr(0, 46));
            row.erase(0, 46);
        }
        lines.push_back(row);
    }
    constexpr int height = 22;
    const int pages = std::max(1, (int(lines.size()) + height - 1) / height);
    int page = 0;
    bool redraw = true;
    while (aptMainLoop()) {
        if (redraw) {
            top("RUN SETTINGS");
            for (int i = 0; i < height && page * height + i < int(lines.size()); ++i)
                std::printf("\x1b[%d;2H%s", i + 4, lines[page * height + i].c_str());
            bottom();
            std::printf("%s\n  %s\n\n  L/R  Page %d/%d\n  B    Back", run.name.c_str(), run.id.c_str(), page + 1, pages);
            present();
            redraw = false;
        }
        gspWaitForVBlank();
        hidScanInput();
        const auto keys = hidKeysDown();
        if (keys & KEY_B) return;
        if (keys & (KEY_L | KEY_R | KEY_LEFT | KEY_RIGHT)) {
            page = (page + pages + (keys & (KEY_L | KEY_LEFT) ? -1 : 1)) % pages;
            redraw = true;
        }
    }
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
            std::printf("* Current run  /  Newest first\n\n  %s\n  %s\n\n  A  Use this run\n  X  Inspect settings\n  B  Cancel", runs[pos].name.c_str(), runs[pos].id.c_str());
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
        if (keys & KEY_X) inspectRun(runs[pos]);
        if (keys & (KEY_UP | KEY_DOWN)) pos = (pos + int(runs.size()) + (keys & KEY_UP ? -1 : 1)) % int(runs.size());
    }
}
bool menu() {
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
            std::printf("\x1b[23;3H\x1b[36mLeft\x1b[0m  Race: %s   Right: %s",
                        seedRace ? "ON " : "Off", seedRace ? "Sharing locked" : "Share seed");
            std::printf("\x1b[25;3HOfficial generator 1.0.5  /  New 3DS");
            std::printf("\x1b[27;3H\x1b[36mSELECT\x1b[0m   Presets and custom profiles");
            bottom();
            std::printf("\x1b[33;1mA\x1b[0m   Generate and select\n\n  X   Enter a seed name\n  Y   Random name\n\n  R   Randomizer settings\n  L   Saved runs\n");
#ifdef DUSK_RANDO_INTEGRATED
            std::printf("\n  \x1b[33;1mSTART   Play selected run\x1b[0m\n  B       Exit\n");
#else
            std::printf("\n  START   Exit\n\n  Open Twilight Princess 3D after\n  selecting a run.\n");
#endif
            std::printf("\n  %s", seedRace ? "Race: logs and previews disabled" : "Each run has its own save files.");
            present();
        }
        gspWaitForVBlank();
        hidScanInput();
        const auto keys = hidKeysDown();
        redraw = keys != 0;
#ifdef DUSK_RANDO_INTEGRATED
        if (keys & KEY_B) break;
        if (keys & KEY_START) {
            store::Bytes check;
            if (store::load(store::selected(), check)) return true;
            notice("NO VALID RUN", "Generate a seed or select a saved run.");
            continue;
        }
#else
        if (keys & KEY_START) break;
#endif
        try {
            if (keys & KEY_A) {
                generating = true;
                top("GENERATING");
                std::printf("\n  %.44s", config.GetSeed().c_str());
                bottom();
                std::printf("Please keep the SD card inserted.");
                present();
                seedPercent(0);
                const auto name = generate(config);
                generating = false;
#ifdef DUSK_RANDO_INTEGRATED
                notice("RUN SELECTED", name + "\n\n  Return and press START to play.");
#else
                notice("RUN SELECTED", name + "\n\n  Launch Twilight Princess 3D to play.");
#endif
            } else if (keys & KEY_R) {
                editSettings(config);
                saveConfig(config);
            } else if (keys & KEY_SELECT) {
                profiles(config);
            } else if (keys & KEY_L) {
                chooseRun();
            } else if (keys & KEY_DLEFT) {
                seedRace = !seedRace;
            } else if (keys & KEY_DRIGHT) {
                if (seedRace) {
                    notice("RACE MODE", "Sharing is disabled for race setup.");
                    continue;
                }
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
    return false;
}
} // namespace

void seedProgress(const char* message) {
    if (!generating) return;
    consoleSelect(&topScreen);
    std::printf("\x1b[9;3H\x1b[36m%-44.44s\x1b[0m", message);
    gfxFlushBuffers();
    gfxSwapBuffers();
}

#ifdef DUSK_RANDO_INTEGRATED
bool chooseRandomizerRun() {
    consoleInit(GFX_TOP, &topScreen);
    consoleInit(GFX_BOTTOM, &bottomScreen);
    char original[512];
    if (!getcwd(original, sizeof(original))) return false;
    try {
        const bool play = menu();
        if (chdir(original)) throw std::runtime_error("Cannot restore the game directory");
        return play;
    } catch (const std::exception& error) {
        notice("STARTUP ERROR", error.what());
        return false;
    }
}
#else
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
#endif
