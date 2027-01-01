#include <bit>
#include <iostream>
#include "generator/randomizer.hpp"
#include "src/randomizer_context.hpp"

namespace fs = std::filesystem;
static_assert(RandomizerContext::FORMAT_VERSION == 3);
static_assert(std::endian::native == std::endian::little);

RandomizerContext WriteSeedData(randomizer::logic::world::World* world);

static fs::path seedPath;
fs::path RandomizerContext::GetSeedDataPath() const {
    return seedPath;
}

int main(int argc, char** argv) try {
    if (argc < 2 || argc > 3 || !*argv[1] || (argc == 3 && !*argv[2])) {
        std::cerr << "Usage: dusk_seed OUTPUT_DIR [SEED]\n"
                     "Reads or creates settings.yaml and preferences.yaml in OUTPUT_DIR.\n"
                     "SEED sets the Seed field in settings.yaml.\n";
        return 2;
    }

    randomizer::Randomizer rando{fs::absolute(argv[1])};
    fs::create_directories(rando.GetBaseOutputPath());
    if (argc == 3) {
        auto& config = rando.GetConfig();
        config.LoadFromFile(rando.GetConfigPath(), rando.GetPrefPath());
        config.SetSeed(argv[2]);
        config.WriteSettingsToFile(rando.GetConfigPath());
    }
    if (auto error = rando.Generate()) {
        throw std::runtime_error(*error);
    }
    if (argc == 3 && rando.GetConfig().GetSeed() != argv[2]) {
        throw std::runtime_error("Could not persist requested seed");
    }

    auto data = WriteSeedData(rando.GetWorld());
    data.mHash = rando.GetConfig().GetHash();
    seedPath = rando.GetSeedOutputPath() / "seed.dat.tmp";
    if (auto error = data.WriteToFile()) {
        throw std::runtime_error(*error);
    }
    // Check the serialized file with the mod's own loader before publishing it.
    RandomizerContext loaded;
    if (auto error = loaded.LoadFromHash(data.mHash)) {
        throw std::runtime_error(*error);
    }
    if (loaded.mHash != data.mHash || loaded.mSettings != data.mSettings ||
        loaded.mTreasureChestOverrides != data.mTreasureChestOverrides ||
        loaded.mEntranceOverrides != data.mEntranceOverrides ||
        loaded.mTextOverrides != data.mTextOverrides) {
        throw std::runtime_error("Seed data did not survive readback");
    }
    const auto output = rando.GetSeedOutputPath() / "seed.dat";
    fs::rename(seedPath, output);
    std::cout << output.string() << '\n';
    return 0;
} catch (const std::exception& error) {
    std::cerr << "dusk_seed: " << error.what() << '\n';
    return 1;
}
