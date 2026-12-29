#include <bit>
#include "generator/randomizer.hpp"
#include "generator/utility/text.hpp"
#include "generator/utility/file.hpp"
#include "generator/utility/log.hpp"
#include "generator/logic/item_pool.hpp"
#include "generator/logic/location.hpp"
#include "generator/logic/entrance_shuffle.hpp"
#include "generator/seedgen/settings.hpp"
#include "generator/seedgen/seed.hpp"
#include "src/randomizer_context.hpp"
#include "rando_storage.hpp"
#include "generator_heap.hpp"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <list>
#include <vector>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <3ds.h>

namespace store = dusk::rando::storage;
extern "C" void OSReport(const char*,...);
using Config = randomizer::seedgen::config::Config;
void editSettings(Config&);
std::string nameLookupOverride(const std::string& locationName);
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
static char dataPath[256] = "";
#if defined(DUSK_RANDO_INTEGRATED)
namespace {
std::atomic<unsigned> genPercentValue{0};
std::atomic<int> genState{0};  // 0 idle, 1 running, 2 success, 3 error
std::atomic<bool> genRunning{false};
LightLock genProgressLock;
bool genProgressLockReady;
char genStatusText[72]{};
char genErrorText[192]{};
Thread genThread{};
void setStatus(const char* text) {
    if (!genProgressLockReady) return;
    LightLock_Lock(&genProgressLock);
    std::snprintf(genStatusText, sizeof(genStatusText), "%s", text ? text : "");
    LightLock_Unlock(&genProgressLock);
}
}
#endif
std::filesystem::path RandomizerContext::GetSeedDataPath() const { return std::filesystem::path(dataPath); }
unsigned seedEntropy() { return unsigned(svcGetSystemTick() ^ osGetTime()); }
void seedPercent(unsigned percent) {
#if defined(DUSK_RANDO_INTEGRATED)
    genPercentValue.store(percent, std::memory_order_relaxed);
#else
    if (!generating) return;
    consoleSelect(&topScreen);
    std::printf("\x1b[12;3H\x1b[33;1m%3u%%\x1b[0m  [", percent);
    for (unsigned i = 0; i < 32; ++i) std::putchar(i < percent * 32 / 100 ? '=' : ' ');
    std::printf("]");
    gfxFlushBuffers();
    gfxSwapBuffers();
#endif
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
std::string generate(Config& config) {
    saveConfig(config);
    randomizer::Randomizer world(".");
    if (const auto error = world.Generate()) throw std::runtime_error(*error);
    if (world.GetConfig().GetSeed() != config.GetSeed()) throw std::runtime_error("Seed changed during generation");
    seedPercent(93);
    auto data = WriteSeedData(world.GetWorld());
    data.mHash = world.GetConfig().GetHash();
    auto bytes = packSeed(data);
    const auto id = store::identity(bytes);
    directory(id.c_str());
    const auto temporaryPath = world.GetSeedOutputPath() / "seed.dat.tmp";
    std::snprintf(dataPath, sizeof(dataPath), "%s", temporaryPath.c_str());
    if (auto error = data.WriteToFile()) throw std::runtime_error(*error);
    seedPercent(96);
    RandomizerContext check;
    if (const auto error = check.LoadFromHash(data.mHash)) throw std::runtime_error(*error);
    if (check.mSettings != data.mSettings || check.mTreasureChestOverrides != data.mTreasureChestOverrides ||
        check.mEntranceOverrides != data.mEntranceOverrides || check.mTextOverrides != data.mTextOverrides)
        throw std::runtime_error("Seed verification failed");
    const auto file = world.GetSeedOutputPath() / "seed.dat";
    if (std::rename(dataPath, file.c_str())) {
        if (errno != EEXIST || std::remove(file.c_str()) || std::rename(dataPath, file.c_str()))
            throw std::runtime_error("Cannot publish seed.dat");
    }
    replaceFile(store::path(id), bytes.data(), bytes.size());
    activate(id);
    seedPercent(100);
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
            std::printf("\x1b[25;3HOfficial generator 1.0.5  /  New 3DS");
            bottom();
            std::printf("\x1b[33;1mA\x1b[0m   Generate and select\n\n  X   Enter a seed name\n  Y   Random name\n\n  R   Randomizer settings\n  L   Saved runs\n");
#ifdef DUSK_RANDO_INTEGRATED
            std::printf("\n  \x1b[33;1mSTART   Play selected run\x1b[0m\n  B       Exit\n");
#else
            std::printf("\n  START   Exit\n\n  Open Twilight Princess 3D after\n  selecting a run.\n");
#endif
            std::printf("\n  Each run has its own save files.");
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
            } else if (keys & KEY_L) {
                chooseRun();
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
#if defined(DUSK_RANDO_INTEGRATED)
    if (!genRunning.load(std::memory_order_relaxed)) return;
    setStatus(message);
#else
    if (!generating) return;
    consoleSelect(&topScreen);
    std::printf("\x1b[9;3H\x1b[36m%-44.44s\x1b[0m", message);
    gfxFlushBuffers();
    gfxSwapBuffers();
#endif
}

#ifdef DUSK_RANDO_INTEGRATED
namespace dusk::rando::host {
namespace {
Config config;
char originalCwd[512];
bool loaded;
std::string message;

void loadHost() {
    if (loaded) return;
    if (!getcwd(originalCwd, sizeof(originalCwd))) throw std::runtime_error("Cannot read working directory");
    if (chdir(store::root)) {
        directory("sdmc:/3ds");
        directory("sdmc:/3ds/zeldatp");
        directory(store::root);
        if (chdir(store::root)) throw std::runtime_error("Cannot enter randomizer folder");
    }
    try {
        config.LoadFromFile("settings.yaml", "preferences.yaml", true, false);
    } catch (...) {
        chdir(originalCwd);
        throw;
    }
    chdir(originalCwd);
    if (!genProgressLockReady) {
        LightLock_Init(&genProgressLock);
        genProgressLockReady = true;
    }
    loaded = true;
}
struct ScopedRoot {
    char saved[512]{};
    ScopedRoot() {
        loadHost();
        if (!getcwd(saved, sizeof(saved)) || chdir(store::root))
            throw std::runtime_error("Cannot enter randomizer folder");
    }
    ~ScopedRoot() { if (saved[0]) chdir(saved); }
};

enum class RowKind : unsigned char { rule, inventory, excluded, pool, spoiler };
struct SettingsRow {
    std::string name;
    randomizer::seedgen::settings::Setting* rule{};
    RowKind kind{RowKind::rule};
    int limit{2};
    int initial{0};
};
struct SettingsModel {
    bool built{};
    std::vector<SettingsRow> rows[4];
    std::vector<int> poolValues;
};
SettingsModel settingsModel;

void syncPools() {
    auto& pools = config.GetSettings().GetModifiableMixedEntrancePools();
    pools.clear();
    auto& rows = settingsModel.rows[3];
    for (int id = 1; id <= 5; ++id) {
        std::list<std::string> pool;
        for (std::size_t i = 0; i < rows.size(); ++i)
            if (settingsModel.poolValues[i] == id) pool.push_back(rows[i].name);
        if (!pool.empty()) pools.push_back(std::move(pool));
    }
}
void buildModel() {
    if (settingsModel.built) return;
    auto& settings = config.GetSettings();
    auto& rules = settingsModel.rows[0];
    for (auto& [name, rule] : settings.GetMap()) {
        auto* info = rule.GetInfo();
        rules.push_back({name, &rule, RowKind::rule, int(info->GetOptions().size()), info->GetDefaultOptionIndex()});
    }
    std::sort(rules.begin(), rules.end(), [](const SettingsRow& a, const SettingsRow& b) {
        return a.rule->GetInfo()->GetID() < b.rule->GetInfo()->GetID();
    });
    rules.push_back({"Generate Spoiler Log", nullptr, RowKind::spoiler, 2, 1});
    for (auto& [name, count] : randomizer::logic::item_pool::GetValidStartingInventoryItems())
        settingsModel.rows[1].push_back({name, nullptr, RowKind::inventory, count + 1, 0});
    for (auto& name : randomizer::logic::location::GetAllRandomizerLocationNames())
        settingsModel.rows[2].push_back({name, nullptr, RowKind::excluded, 2, 0});
    auto& pools = settings.GetModifiableMixedEntrancePools();
    auto& poolRows = settingsModel.rows[3];
    for (auto& name : randomizer::logic::entrance_shuffle::GetPossibleMixedPoolTypes()) {
        int value = 0, index = 0;
        for (const auto& pool : pools) {
            ++index;
            if (std::find(pool.begin(), pool.end(), name) != pool.end()) value = index;
        }
        settingsModel.poolValues.push_back(value);
        poolRows.push_back({name, nullptr, RowKind::pool, 6, 0});
    }
    settingsModel.built = true;
}
const char* rowValue(const SettingsRow& row, std::string& temp) {
    if (row.rule) { temp = row.rule->GetCurrentOption(); return temp.c_str(); }
    auto& settings = config.GetSettings();
    switch (row.kind) {
    case RowKind::spoiler:
        temp = config.IsGeneratingSpoilerLog() ? "On" : "Off"; break;
    case RowKind::inventory: {
        auto& inv = settings.GetModifiableStartingInventory();
        auto it = inv.find(row.name);
        temp = std::to_string(it == inv.end() ? 0 : it->second);
        break;
    }
    case RowKind::excluded:
        temp = settings.GetModifiableExcludedLocations().contains(row.name) ? "On" : "Off"; break;
    case RowKind::pool: {
        auto& rows = settingsModel.rows[3];
        auto index = std::size_t(&row - rows.data());
        const int value = index < settingsModel.poolValues.size() ? settingsModel.poolValues[index] : 0;
        temp = value ? "Pool " + std::to_string(value) : "Separate";
        break;
    }
    default: break;
    }
    return temp.c_str();
}
void generationWorker(void*) {
    generator_heap::enterThread();
    try {
        ScopedRoot root;
        (void)generate(config);
        genRunning.store(false, std::memory_order_release);
        genState.store(2, std::memory_order_release);
    } catch (const std::exception& error) {
        std::snprintf(genErrorText, sizeof(genErrorText), "%s", error.what());
        genRunning.store(false, std::memory_order_release);
        genState.store(3, std::memory_order_release);
    } catch (...) {
        std::snprintf(genErrorText, sizeof(genErrorText), "Unknown generation error");
        genRunning.store(false, std::memory_order_release);
        genState.store(3, std::memory_order_release);
    }
    generator_heap::leaveThread();
}
}

bool ready() {
    try { loadHost(); message.clear(); return true; }
    catch (const std::exception& error) { message = error.what(); return false; }
}
const char* seedName() {
    static char text[48] = "";
    try { loadHost(); std::snprintf(text, sizeof(text), "%s", config.GetSeed().c_str()); message.clear(); }
    catch (const std::exception& error) { message = error.what(); }
    return text;
}
void setSeed(const char* value) {
    try {
        ScopedRoot root;
        config.SetSeed(value ? value : "");
        saveConfig(config);
        message.clear();
    } catch (const std::exception& error) { message = error.what(); }
}
void randomSeed() {
    try {
        ScopedRoot root;
        config.SetSeed(randomizer::seedgen::seed::GenerateSeed());
        saveConfig(config);
        message.clear();
    } catch (const std::exception& error) { message = error.what(); }
}
const char* error() { return message.c_str(); }

bool settingsCommit() {
    try { loadHost(); ScopedRoot root; saveConfig(config); message.clear(); return true; }
    catch (const std::exception& error) { message = error.what(); return false; }
}
unsigned settingsGroupCount() { return 4; }
const char* settingsGroupName(unsigned group) {
    static constexpr const char* names[] = {"Rules", "Starting Inventory", "Excluded Locations", "Mixed Entrances"};
    return group < 4 ? names[group] : "";
}
unsigned settingsRowCount(unsigned group) {
    if (group >= 4) return 0;
    try { loadHost(); buildModel(); return unsigned(settingsModel.rows[group].size()); }
    catch (...) { return 0; }
}
const char* settingsRowName(unsigned group, unsigned row) {
    if (group >= 4) return "";
    try {
        loadHost(); buildModel();
        auto& rows = settingsModel.rows[group];
        return row < rows.size() ? rows[row].name.c_str() : "";
    } catch (...) { return ""; }
}
const char* settingsRowValue(unsigned group, unsigned row) {
    static std::string text;
    if (group >= 4) return "";
    try {
        loadHost(); buildModel();
        auto& rows = settingsModel.rows[group];
        if (row >= rows.size()) return "";
        return rowValue(rows[row], text);
    } catch (...) { return ""; }
}
bool settingsCycle(unsigned group, unsigned row, int direction) {
    try {
        loadHost(); buildModel(); ScopedRoot root;
        if (group >= 4) return false;
        auto& rows = settingsModel.rows[group];
        if (row >= rows.size()) return false;
        auto& r = rows[row];
        auto& settings = config.GetSettings();
        if (r.rule) {
            const int count = int(r.rule->GetInfo()->GetOptions().size());
            if (count > 0) r.rule->SetCurrentOption((r.rule->GetCurrentOptionIndex() + direction + count) % count);
        } else {
            int value = 0;
            if (r.kind == RowKind::spoiler) {
                value = config.IsGeneratingSpoilerLog() ? 1 : 0;
                value = (value + direction + 2) % 2;
                config.SetGeneratingSpoilerLog(value != 0);
            } else if (r.kind == RowKind::inventory) {
                auto& inv = settings.GetModifiableStartingInventory();
                value = inv.contains(r.name) ? inv[r.name] : 0;
                value = (value + direction + r.limit) % r.limit;
                if (value) inv[r.name] = value; else inv.erase(r.name);
            } else if (r.kind == RowKind::excluded) {
                auto& excluded = settings.GetModifiableExcludedLocations();
                value = excluded.contains(r.name) ? 1 : 0;
                value = (value + direction + 2) % 2;
                if (value) excluded.insert(r.name); else excluded.erase(r.name);
            } else if (r.kind == RowKind::pool) {
                auto index = std::size_t(&r - rows.data());
                if (index >= settingsModel.poolValues.size()) settingsModel.poolValues.resize(rows.size());
                value = (settingsModel.poolValues[index] + direction + r.limit) % r.limit;
                settingsModel.poolValues[index] = value;
                syncPools();
            }
        }
        saveConfig(config);
        message.clear();
        return true;
    } catch (const std::exception& error) { message = error.what(); return false; }
}
bool settingsResetRow(unsigned group, unsigned row) {
    try {
        loadHost(); buildModel(); ScopedRoot root;
        if (group >= 4) return false;
        auto& rows = settingsModel.rows[group];
        if (row >= rows.size()) return false;
        auto& r = rows[row];
        auto& settings = config.GetSettings();
        if (r.rule) {
            r.rule->SetCurrentOption(r.rule->GetInfo()->GetDefaultOptionIndex());
        } else if (r.kind == RowKind::spoiler) {
            config.SetGeneratingSpoilerLog(r.initial != 0);
        } else if (r.kind == RowKind::inventory) {
            settings.GetModifiableStartingInventory().erase(r.name);
        } else if (r.kind == RowKind::excluded) {
            settings.GetModifiableExcludedLocations().erase(r.name);
        } else if (r.kind == RowKind::pool) {
            auto index = std::size_t(&r - rows.data());
            if (index < settingsModel.poolValues.size()) settingsModel.poolValues[index] = 0;
            syncPools();
        }
        saveConfig(config);
        message.clear();
        return true;
    } catch (const std::exception& error) { message = error.what(); return false; }
}

unsigned runCount() {
    try { loadHost(); ScopedRoot root; return unsigned(library().size()); }
    catch (...) { return 0; }
}
int activeRunIndex() {
    try {
        loadHost(); ScopedRoot root;
        const auto active = store::selected();
        const auto runs = library();
        for (std::size_t i = 0; i < runs.size(); ++i) if (runs[i].id == active) return int(i);
    } catch (...) {}
    return -1;
}
const char* runName(unsigned index) {
    static char text[64] = "";
    try {
        loadHost(); ScopedRoot root;
        const auto runs = library();
        std::snprintf(text, sizeof(text), "%s", index < runs.size() ? runs[index].name.c_str() : "");
    } catch (...) { text[0] = 0; }
    return text;
}
bool activateRun(unsigned index) {
    try {
        loadHost(); ScopedRoot root;
        const auto runs = library();
        if (index >= runs.size()) return false;
        activate(runs[index].id);
        message.clear();
        return true;
    } catch (const std::exception& error) { message = error.what(); return false; }
}

bool startGeneration() {
    try {
        loadHost();
        if (genState.load() == 1) return false;
        {
            buildModel();
            ScopedRoot root;
            syncPools();
            saveConfig(config);
        }
        // Load the generator's persistent text tables and locale on the main
        // thread: they outlive the worker and must not point into its pool.
        (void)randomizer::getTextDatabase();
        {
            randomizer::Text warm("A");
            warm.Capitalize();
        }
        (void)randomizer::utility::file::isRoot(std::filesystem::path("A"));
        (void)randomizer::logic::item_pool::GetValidStartingInventoryItems();
        (void)randomizer::logic::location::GetAllRandomizerLocationNames();
        (void)randomizer::logic::entrance_shuffle::GetPossibleMixedPoolTypes();
        (void)nameLookupOverride("A");
        (void)RandomizerContext::SettingToEnum("A");
        (void)RandomizerContext::OptionToEnum("A");
        (void)randomizer::utility::log::LogInfo::getSeedHash();
        (void)randomizer::utility::log::ErrorLog::getInstance();
        (void)YAML::Dump(config.SettingsToYaml());
        {
            std::ifstream in("sdmc:/3ds/zeldatp/randomizer/active.txt", std::ios::binary);
            char byte = 0;
            in.get(byte);
            std::ofstream out("sdmc:/3ds/zeldatp/randomizer/.warm", std::ios::binary);
            out.put('0');
        }
        std::remove("sdmc:/3ds/zeldatp/randomizer/.warm");
        genPercentValue.store(0);
        genState.store(1);
        genRunning.store(true);
        {
            LightLock_Lock(&genProgressLock);
            genStatusText[0] = 0;
            LightLock_Unlock(&genProgressLock);
        }
        genErrorText[0] = 0;
        genThread = threadCreate(generationWorker, nullptr, 512u << 10, 0x3A, -1, false);
        if (!genThread) throw std::runtime_error("Cannot start generator thread");
        message.clear();
        return true;
    } catch (const std::exception& error) {
        genRunning.store(false);
        genState.store(0);
        message = error.what();
        return false;
    }
}
int generationState() { return genState.load(std::memory_order_acquire); }
void finishGeneration() {
    if (genThread) {
        threadJoin(genThread, UINT64_MAX);
        threadFree(genThread);
        genThread = nullptr;
    }
}
void setGeneratorPool(void* base, unsigned long bytes, bool large) {
    generator_heap::configure(base, std::size_t(bytes), large);
}
void addGeneratorPool(void* base, unsigned long bytes, bool large) {
    generator_heap::addSegment(base, std::size_t(bytes), large);
}
void clearGeneratorPool() {
    randomizer::utility::log::ErrorLog::getInstance().clearLastErrors();
    if (const auto live = generator_heap::liveBytes())
        OSReport("Generator pool warning: %u live bytes\n", unsigned(live));
    generator_heap::release();
}
void clearGenerationResult() { genState.store(0, std::memory_order_release); }
unsigned generationPercent() { return genPercentValue.load(std::memory_order_relaxed); }
const char* generationStatus() {
    static char text[72];
    if (genProgressLockReady) {
        LightLock_Lock(&genProgressLock);
        std::snprintf(text, sizeof(text), "%s", genStatusText);
        LightLock_Unlock(&genProgressLock);
    } else text[0] = 0;
    return text;
}
const char* generationError() { return genErrorText; }
} // namespace dusk::rando::host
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
