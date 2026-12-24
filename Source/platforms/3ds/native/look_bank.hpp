#pragma once
// Looks: the combiner programs the game's 2D panes, fonts, particles and
// hand-made effects describe, converted on the Mac into native programs
// (Tools/3ds/native_look_bank.py, LOOK_BANK_FORMAT.md).
//
// The game still writes a look as the original program (LookSource: stage
// inputs, operations, orders, registers, konst colours, swap tables). Here a
// look is only a key: its structure, without the register and konst values.
// The key finds the native program converted offline; the values travel as
// the draw's parameters (MaterialParameters). Nothing plans a combiner on
// the console. Two banks answer: the one built into the program (the looks
// the game code writes, look_bank_builtin.inc) and the one on the SD card
// (the looks the disc's BLO screens carry, native/looks.dnl).
#include "contracts.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
namespace dusk::pica {
// ---- the authored program ---------------------------------------------------
// Stage inputs use the authored selector codes (colour 0..15, alpha 0..7),
// raster 0/1 a colour channel, 5/6 bump alpha, 7 zero; colours are the four
// signed registers (index 0 = PREV, 1..3 = registers 0..2), konst the four
// konst colours, swaps the four swap tables.
struct LookOperation {
    std::uint8_t operation,bias,scale,clamp,output;
};
struct LookStage {
    std::array<std::uint8_t,4> color{},alpha{};
    LookOperation colorOp{},alphaOp{};
    std::uint8_t coordinate{},texture{},raster{},rasterSwap{},textureSwap{};
    std::uint8_t konstColor{},konstAlpha{};
    bool textureEnabled{};
    std::uint32_t indirect{};
};
struct LookSource {
    std::array<LookStage,16> stages{};
    std::array<std::array<std::int16_t,4>,4> colors{};
    std::array<std::array<std::uint8_t,4>,4> konst{},swaps{};
    std::uint8_t colorValid{},konstValid{},swapValid{};
    std::uint8_t stageCount{},texgenCount{},channelCount{},indirectCount{};
};
// ---- keys ---------------------------------------------------------------------
constexpr unsigned lookKeyStageBytes=31,maxLookKeyBytes=2+16*lookKeyStageBytes;
struct LookKey {
    std::array<std::uint8_t,maxLookKeyBytes> bytes;
    std::uint16_t size{};
    std::uint32_t hash{};
};
enum class LookKeyError:std::uint8_t {none,stageCount,indirect,swapTable,konst,initialPrevious,registerUnset};
// The canonical key of a program (LOOK_BANK_FORMAT.md, "Keys"); false when
// the program has none (a stage reads something it never set).
bool lookKey(const LookSource&,LookKey&,LookKeyError* = nullptr);
// FNV-1a, 32 bits.
std::uint32_t lookHash(const std::uint8_t*,std::size_t);
// The parameters of a program's values: vectors 0-2 its registers 0-2 (bytes),
// 3-6 its konst colours, the signed registers as they are.
void lookParameters(const LookSource&,MaterialParameters&);
// ---- banks --------------------------------------------------------------------
// One converted look: the native stages (Stage::constantBindings read the
// parameters above) and, per texture unit, the authored map and coordinate.
struct LookEntry {
    std::array<Stage,6> stages{};
    std::uint8_t stageCount{},textureMask{},units{};
    std::array<std::uint8_t,3> maps{},coordinates{};
    std::uint8_t bufferRgbMask{},bufferAlphaMask{};
    std::uint32_t bufferColor{};
};
enum class LookBankError:std::uint8_t {none,size,magic,version,layout,crc,order,record};
class LookBank {
public:
    // Checks every byte of `data` (kept, not copied: it must outlive the bank).
    bool open(const std::uint8_t* data,std::size_t bytes,LookBankError* = nullptr);
    bool ready()const{return data_!=nullptr;}
    unsigned count()const{return count_;}
    bool find(const LookKey&,LookEntry&)const;
    // Entry `index` in bank order and its key (tests).
    bool entry(unsigned index,LookEntry&,const std::uint8_t** key=nullptr,std::uint16_t* keySize=nullptr)const;
private:
    const std::uint8_t* data_{};
    unsigned count_{};
};
namespace looks {
// The built-in bank and looks.dnl of data.twilight. False (no bank in use)
// when either is missing or invalid.
bool initialize();
bool ready();
struct Statistics {unsigned long found,missing,noKey;unsigned builtin,card;};
// The converted look of `source`, or false (counted). `key` receives the key
// of a miss when there is one (for the report).
bool find(const LookSource&,LookEntry&,LookKey* key=nullptr);
Statistics statistics();
// Tests: the built-in bank; open the banks from memory (the card bank may be null).
const LookBank& builtinBank();
bool initializeFrom(const std::uint8_t* card,std::size_t cardBytes);
void reset();
}
}
