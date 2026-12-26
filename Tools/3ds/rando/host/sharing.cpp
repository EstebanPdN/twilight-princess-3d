#include "generator/seedgen/config.hpp"
#include "generator/logic/item_pool.hpp"
#include "qrcodegen.h"
#include "quirc.h"
#include <3ds.h>
#include <algorithm>
#include <cstdio>
#include <memory>
#include <stdexcept>

using Config = randomizer::seedgen::config::Config;
extern PrintConsole topScreen, bottomScreen;

namespace {
// A bare desktop permalink has no spoiler preference. That preference affects
// the official RNG, so retain it explicitly when exchanging runs on console.
constexpr size_t limit = 640;

Config decode(std::string text) {
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
    if (text.starts_with("Permalink: ")) text.erase(0, 11);
    const bool spoiler = !text.starts_with("TP3D1:0:");
    if (!spoiler || text.starts_with("TP3D1:1:")) text.erase(0, 8);
    if (text.empty() || text.size() > limit || text.size() % 4 ||
        text.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=") != text.npos)
        throw std::runtime_error("Invalid seed code");
    Config next;
    if (auto error = next.LoadFromPermalink(text)) throw std::runtime_error(*error);
    const auto seed = next.GetSeed();
    if (seed.empty() || seed.size() > 160 || std::ranges::any_of(seed, [](unsigned char c) { return c < 32 || c == 127; }))
        throw std::runtime_error("Invalid seed name");
    const auto& limits = randomizer::logic::item_pool::GetValidStartingInventoryItems();
    for (const auto& [name, count] : next.GetSettings().GetStartingInventory())
        if (count > limits.at(name)) throw std::runtime_error("Invalid starting inventory");
    if (next.GetPermalink() != text) throw std::runtime_error("Incompatible or damaged seed code");
    next.SetGeneratingSpoilerLog(spoiler);
    return next;
}

void prompt(const char* message) {
    consoleSelect(&bottomScreen);
    consoleClear();
    std::printf("\x1b[2;3H%s", message);
    gfxFlushBuffers();
    gfxSwapBuffers();
}

// consoleInit uses a single RGB565 framebuffer, stored in rotated columns.
template<class Pixel> void paint(Pixel pixel) {
    auto* fb = reinterpret_cast<u16*>(gfxGetFramebuffer(GFX_TOP, GFX_LEFT, nullptr, nullptr));
    for (int x = 0; x < 400; ++x)
        for (int y = 0; y < 240; ++y) fb[x * 240 + 239 - y] = pixel(x, y);
    gfxFlushBuffers();
    gfxSwapBuffers();
}

void displayCode(const std::string& code) {
    u8 qr[qrcodegen_BUFFER_LEN_MAX], temp[qrcodegen_BUFFER_LEN_MAX];
    if (!qrcodegen_encodeText(code.c_str(), temp, qr, qrcodegen_Ecc_MEDIUM, 1, 22, qrcodegen_Mask_AUTO, true))
        throw std::runtime_error("Seed is too long for this screen");
    const int side = qrcodegen_getSize(qr), scale = 240 / (side + 8);
    const int left = (400 - side * scale) / 2, top = (240 - side * scale) / 2;
    paint([&](int x, int y) {
        return x >= left && y >= top && qrcodegen_getModule(qr, (x - left) / scale, (y - top) / scale) ? 0 : 0xffff;
    });
}

struct Camera {
    bool ready = false;
    ~Camera() {
        if (ready) {
            CAMU_StopCapture(PORT_CAM1);
            CAMU_Activate(SELECT_NONE);
            camExit();
        }
    }
};

std::string scan() {
    constexpr int width = 640, height = 480;
    std::unique_ptr<quirc, decltype(&quirc_destroy)> decoder(quirc_new(), quirc_destroy);
    std::unique_ptr<u16, decltype(&linearFree)> frame(static_cast<u16*>(linearAlloc(width * height * 2)), linearFree);
    if (!decoder || !frame || quirc_resize(decoder.get(), width, height)) throw std::bad_alloc();
    Camera camera;
    u32 transfer = 0;
    camera.ready = R_SUCCEEDED(camInit());
    if (!camera.ready || R_FAILED(CAMU_SetSize(SELECT_OUT1, SIZE_VGA, CONTEXT_A)) ||
        R_FAILED(CAMU_SetOutputFormat(SELECT_OUT1, OUTPUT_YUV_422, CONTEXT_A)) ||
        R_FAILED(CAMU_GetMaxBytes(&transfer, width, height)) ||
        R_FAILED(CAMU_SetTransferBytes(PORT_CAM1, transfer, width, height)) ||
        R_FAILED(CAMU_Activate(SELECT_OUT1)) || R_FAILED(CAMU_ClearBuffer(PORT_CAM1)) ||
        R_FAILED(CAMU_StartCapture(PORT_CAM1))) throw std::runtime_error("Outer camera unavailable");
    prompt("Point at a Dusklight seed QR.\n\n  B   Cancel");
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown() & KEY_B) return {};
        Handle event;
        if (R_FAILED(CAMU_SetReceiving(&event, frame.get(), PORT_CAM1, width * height * 2, transfer)))
            throw std::runtime_error("Cannot receive camera image");
        const auto result = svcWaitSynchronization(event, 2000000000LL);
        svcCloseHandle(event);
        if (R_FAILED(result)) throw std::runtime_error("Camera timed out");
        u8* gray = quirc_begin(decoder.get(), nullptr, nullptr);
        for (int i = 0; i < width * height; ++i) gray[i] = u8(frame.get()[i]);
        paint([&](int x, int y) {
            if (x < 40 || x >= 360) return 0;
            const int l = gray[y * 2 * width + (x - 40) * 2];
            return ((l >> 3) << 11) | ((l >> 2) << 5) | (l >> 3);
        });
        quirc_end(decoder.get());
        for (int i = 0; i < quirc_count(decoder.get()); ++i) {
            quirc_code code;
            quirc_data data;
            quirc_extract(decoder.get(), i, &code);
            if (quirc_decode(&code, &data)) {
                quirc_flip(&code);
                if (quirc_decode(&code, &data)) continue;
            }
            if (data.payload_len > int(limit)) throw std::runtime_error("QR payload too large");
            return {reinterpret_cast<char*>(data.payload), size_t(data.payload_len)};
        }
    }
    return {};
}
} // namespace

std::optional<Config> shareSeed(Config& config, void (*writeFile)(const std::string&, const void*, size_t)) {
    if (config.IsUsingPlandomizer()) throw std::runtime_error("Plandomizer files cannot be shared");
    const auto code = std::string(config.IsGeneratingSpoilerLog() ? "TP3D1:1:" : "TP3D1:0:") + config.GetPermalink();
    displayCode(code);
    prompt("SHARE SEED AND SETTINGS\n\n  QR shows the current settings,\n  not a previously selected run.\n\n  X   Export to share.txt\n  Y   Import from share.txt\n  A   Scan with outer camera\n  B   Back");
    while (aptMainLoop()) {
        gspWaitForVBlank();
        hidScanInput();
        const auto keys = hidKeysDown();
        if (keys & KEY_B) break;
        if (keys & KEY_X) {
            writeFile("share.txt", code.data(), code.size());
            prompt("Saved randomizer/share.txt\n\n  Y   Import file\n  A   Scan QR\n  B   Back");
        } else if (keys & (KEY_A | KEY_Y)) {
            std::string input;
            if (keys & KEY_A) {
                input = scan();
                if (input.empty()) return {};
            } else {
                FILE* f = std::fopen("share.txt", "rb");
                if (!f) throw std::runtime_error("Cannot open randomizer/share.txt");
                char buffer[limit + 1];
                const auto size = std::fread(buffer, 1, sizeof(buffer), f);
                const bool ok = std::feof(f) && !std::ferror(f);
                std::fclose(f);
                if (!ok || !size) throw std::runtime_error("Invalid share.txt size or read error");
                input.assign(buffer, size);
            }
            auto next = decode(input);
            consoleSelect(&topScreen);
            consoleClear();
            std::printf("\x1b[3;3HIMPORT SEED\n\n  %.44s\n\n  Spoiler log: %s", next.GetSeed().c_str(),
                        next.IsGeneratingSpoilerLog() ? "On" : "Off");
            prompt("Replace your name and settings?\n  Saved runs are not changed.\n\n  A   Apply\n  B   Cancel");
            while (aptMainLoop()) {
                gspWaitForVBlank();
                hidScanInput();
                const auto answer = hidKeysDown();
                if (answer & KEY_B) return {};
                if (answer & KEY_A) return next;
            }
        }
    }
    return {};
}
