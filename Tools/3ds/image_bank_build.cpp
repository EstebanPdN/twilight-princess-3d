// Mac-only converter: the disc images the console's image cache serves from
// native/images.dni (Source/platforms/3ds/native/image_bank.hpp layout,
// IMAGE_BANK_FORMAT.md). Never linked on 3DS. Built and run by
// Tools/3ds/native_image_bank.py.
//
// Sources: every stand-alone .bti and JPC particle texture of the disc
// (pretexture_walk.hpp, the runtime's own disc and archive readers). Model
// TEX1 images are left out: models draw from their own converted packs.
// Only the formats the console does not pack itself (image_pack.hpp):
// RGB565, CMPR and the palette formats. Each image is stored as the old GX
// decoder stored it for the image cache (texture_gx.cpp, compact plan, all
// padding filled); an image with several levels is also stored as its first
// level alone (texture records point at the first level only), sharing the
// bytes when the storage format is the same.
//
// Images are grouped by the disc file they come from, in that file's order,
// and cut into chunks of at most --window bytes; the runtime reads a whole
// chunk at the first image a screen needs from it.
#include "pretexture_walk.hpp"
#include "../../Source/platforms/3ds/native/image_bank.hpp"
#include "../../Source/platforms/3ds/native/image_pack.hpp"
#include "image_bank_write.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <tuple>
#include <vector>

using namespace dusk::native;
namespace bank = dusk::pica::imagebank;
using pretexture::Bytes;
using imagebankwrite::Image;
using imagebankwrite::Entry;
namespace {
bool tex1Path(const std::string& p) {
    const auto hash = p.rfind('#');
    if (hash == std::string::npos || hash + 1 >= p.size()) return false;
    return std::all_of(p.begin() + long(hash) + 1, p.end(), [](char c) { return c >= '0' && c <= '9'; });
}
const char* gxName(unsigned f) {
    switch (f) { case 4: return "RGB565"; case 8: return "C4"; case 9: return "C8"; case 10: return "C14X2"; case 14: return "CMPR"; }
    return "?";
}
}

int main(int argc, char** argv) {
    std::string discPath, output, reportPath;
    std::uint32_t window = 256u << 10;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string { if (i + 1 >= argc) { std::fprintf(stderr, "%s needs a value\n", a.c_str()); std::exit(2); } return argv[++i]; };
        if (a == "--disc") discPath = next();
        else if (a == "--output") output = next();
        else if (a == "--report") reportPath = next();
        else if (a == "--window") window = std::uint32_t(std::stoul(next()));
        else { std::fprintf(stderr, "unknown argument %s\n", a.c_str()); return 2; }
    }
    if (discPath.empty() || output.empty() || !window || window > bank::maxWindowBytes || window % 64) {
        std::fprintf(stderr, "usage: image_bank_build --disc game.iso --output images.dni [--report r.json] [--window bytes]\n");
        return 2;
    }
    const auto start = std::chrono::steady_clock::now();
    DiscImage disc;
    if (const auto s = disc.open(discPath.c_str()); s != DiscImageStatus::ready) { std::fprintf(stderr, "disc: %s\n", discImageStatusText(s)); return 3; }
    std::vector<Image> images;
    imagebankwrite::Entries entries;
    std::uint64_t seen = 0, tex1 = 0, packed = 0, refused = 0, duplicates = 0, firstLevels = 0, sharedFirst = 0;
    std::map<unsigned, std::pair<std::uint64_t, std::uint64_t>> perFormat; // count, stored bytes
    auto keyOf = [](std::span<const std::uint8_t> bti, bank::Shape& shape, bank::Key& key) {
        if (!bank::shapeOf(bti, shape)) return false;
        key = bank::keyOf(shape, bti.subspan(shape.dataOffset, shape.sourceBytes),
                          shape.paletteEntries ? bti.subspan(shape.paletteOffset, std::size_t(shape.paletteEntries) * 2)
                                               : std::span<const std::uint8_t>{});
        return true;
    };
    pretexture::Walker walker([&](const pretexture::Found& f) {
        ++seen;
        if (tex1Path(f.path)) { ++tex1; return; }
        const Bytes& bti = f.normalized;
        bank::Shape shape; bank::Key key;
        if (!keyOf(bti, shape, key)) { ++refused; return; }
        if (dusk::pica::imagepack::packable(shape.gxFormat)) { ++packed; return; }
        if (entries.count(key)) { ++duplicates; return; }
        NativeTexturePlan plan;
        if (!inspectNativeTexture(bti, plan, false, false, true)) { ++refused; return; }
        Image image;
        image.pixels.resize(plan.outputBytes);
        if (!decodeNativeTexture(bti, plan, image.pixels, false) ||
            plan.outputBytes != bank::storedBytes(bank::Stored(plan.format), shape.width, shape.height, shape.mipCount)) {
            std::fprintf(stderr, "decode failed: %s\n", f.path.c_str()); std::exit(6);
        }
        const auto cut = f.path.find_first_of(":#");
        image.group = f.path.substr(0, cut);
        image.path = f.path;
        const std::size_t at = images.size();
        entries[key] = {key, bank::Stored(plan.format), at, std::uint32_t(plan.outputBytes)};
        auto& pf = perFormat[shape.gxFormat]; ++pf.first; pf.second += plan.outputBytes;
        images.push_back(std::move(image));
        if (shape.mipCount > 1) {
            // The first level alone, as acquireRaw keys a texture record.
            Bytes first(bti.begin(), bti.begin() + 32);
            first[24] = 1;
            const auto level0 = bank::levelBytes(shape.gxFormat, shape.width, shape.height);
            first.insert(first.end(), bti.begin() + shape.dataOffset, bti.begin() + shape.dataOffset + long(level0));
            if (shape.paletteEntries) {
                const std::uint32_t po = std::uint32_t(first.size());
                for (unsigned n = 0; n < 4; ++n) first[12 + n] = std::uint8_t(po >> (24 - 8 * n));
                first.insert(first.end(), bti.begin() + shape.paletteOffset,
                             bti.begin() + shape.paletteOffset + long(shape.paletteEntries) * 2);
            }
            bank::Shape s1; bank::Key k1; NativeTexturePlan p1;
            if (!keyOf(first, s1, k1) || !inspectNativeTexture(first, p1, false, false, true)) { ++refused; return; }
            if (entries.count(k1)) return;
            ++firstLevels;
            if (p1.format == plan.format) {
                ++sharedFirst;
                entries[k1] = {k1, bank::Stored(p1.format), at, std::uint32_t(p1.outputBytes)};
                return;
            }
            Image alone;
            alone.pixels.resize(p1.outputBytes);
            if (!decodeNativeTexture(first, p1, alone.pixels, false)) { std::fprintf(stderr, "decode failed: %s level 0\n", f.path.c_str()); std::exit(6); }
            alone.group = images[at].group; alone.path = f.path + " level 0";
            entries[k1] = {k1, bank::Stored(p1.format), images.size(), std::uint32_t(p1.outputBytes)};
            images.push_back(std::move(alone));
        }
    });
    if (!walker.walkDisc(disc)) { std::fprintf(stderr, "disc walk failed\n"); return 7; }
    if (entries.empty()) { std::fprintf(stderr, "no images\n"); return 8; }

    Bytes file;
    imagebankwrite::Layout layout;
    if (!imagebankwrite::write(entries, images, window, file, layout)) { std::fprintf(stderr, "too many chunks\n"); return 9; }
    const std::string partial = output + ".partial";
    std::FILE* out = std::fopen(partial.c_str(), "wb");
    if (!out || std::fwrite(file.data(), 1, file.size(), out) != file.size() || std::fclose(out)) { std::perror("write"); return 10; }

    // Read back through the console's reader: every key found, every image
    // byte-identical, chunk reads counted.
    bank::Bank check;
    if (const auto s = check.open(imagebankwrite::sourceOf(file)); s != bank::Bank::Status::ready) {
        std::fprintf(stderr, "read-back: %s\n", bank::Bank::statusText(s)); return 11;
    }
    for (const auto& [key, e] : entries) {
        bank::Record r;
        Bytes got(e.bytes);
        if (!check.find(key, r) || r.bytes != e.bytes || r.stored != e.stored || !check.fetch(r, got.data()) ||
            std::memcmp(got.data(), images[e.image].pixels.data(), e.bytes)) {
            std::fprintf(stderr, "read-back mismatch: %s\n", images[e.image].path.c_str()); return 12;
        }
    }
    const auto& st = check.statistics();
    check.close();
    if (std::rename(partial.c_str(), output.c_str())) { std::perror("rename"); return 13; }
    const std::uint32_t largest = layout.largest; const std::size_t groups = layout.groups;
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("images.dni: %zu keys (%llu first-level keys, %llu sharing bytes), %zu stored images, %zu chunks in %zu disc files, "
                "largest chunk %u KiB, %zu bytes; walked %llu images (%llu model TEX1 left out, %llu packed on the console, "
                "%llu duplicates, %llu refused); read-back %lu chunk reads + %lu direct, %.1f s\n",
                entries.size(), (unsigned long long)firstLevels, (unsigned long long)sharedFirst, images.size(), layout.chunks, groups,
                largest >> 10, file.size(), (unsigned long long)seen, (unsigned long long)tex1, (unsigned long long)packed,
                (unsigned long long)duplicates, (unsigned long long)refused, st.chunkReads, st.directReads, seconds);
    if (!reportPath.empty()) {
        std::FILE* j = std::fopen(reportPath.c_str(), "w");
        if (!j) { std::perror("report"); return 14; }
        std::fprintf(j, "{\"keys\": %zu, \"stored_images\": %zu, \"chunks\": %zu, \"disc_files\": %zu, \"largest_chunk\": %u, "
                        "\"window\": %u, \"bytes\": %zu, \"walked\": %llu, \"tex1_left_out\": %llu, \"packed_on_console\": %llu, "
                        "\"duplicates\": %llu, \"refused\": %llu, \"first_level_keys\": %llu, \"first_level_shared\": %llu, \"formats\": {",
                     entries.size(), images.size(), layout.chunks, groups, largest, window, file.size(), (unsigned long long)seen,
                     (unsigned long long)tex1, (unsigned long long)packed, (unsigned long long)duplicates, (unsigned long long)refused,
                     (unsigned long long)firstLevels, (unsigned long long)sharedFirst);
        bool comma = false;
        for (const auto& [f, v] : perFormat) {
            std::fprintf(j, "%s\"%s\": {\"images\": %llu, \"stored_bytes\": %llu}", comma ? ", " : "", gxName(f),
                         (unsigned long long)v.first, (unsigned long long)v.second);
            comma = true;
        }
        std::fprintf(j, "}}\n");
        std::fclose(j);
    }
    return 0;
}
