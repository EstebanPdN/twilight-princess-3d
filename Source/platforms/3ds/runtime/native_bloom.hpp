#pragma once
// The bloom, the monochrome filter and the heat haze of the original
// mDoGph_drawFilterQuad path, as one native pass (native_screen_pass_ctru.cpp).
// Its depth of field, earlier in the picture, is another run of the same pass.
#include "native_depth_of_field.hpp"
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
namespace dusk::native {
// The desktop Dusk filter: each of a blur's eight taps weighs this over 255,
// floor(255/8 * (ratio*16/255)^(1/5)) without a run-time root.
constexpr unsigned bloomTapWeight(unsigned ratio){
    unsigned taps=0;
    for(unsigned i=1;i<=56;++i){
        const std::uint64_t x=i*8;
        if(x*x*x*x*x>std::uint64_t(ratio)*16*255*255*255*255)break;
        taps=i;
    }
    return taps;
}
// It blurs five times, each time from the level before at half its size, and
// adds every level to the next larger one times these over 255.
inline constexpr std::array<unsigned,4> bloomLevels{193,180,160,127};
// The glow the game draws: three blurs of three taps, 32x64 from the bright
// picture, 16x32 from that and 8x16 from that, and the last added to the first
// at the original's last 127/255. `first` is the gain of the original's
// largest level; `wide`, two times over, what its four smaller ones add on an
// even patch. The single 32x64 blur before (side B of the A/B "bloomwide")
// gave 43 to 65 % of the Mac's light and less than half its reach.
struct BloomBlur {unsigned char first,wide;}; // each of a blur's three taps, over 255
inline constexpr auto bloomBlurs=[]{
    std::array<BloomBlur,256> table{};
    for(unsigned ratio=0;ratio<256;++ratio){
        const unsigned taps=bloomTapWeight(ratio);
        const double g=taps*8/255.;
        double rest=g;
        for(unsigned i=0;i<3;++i)rest=g*(1+bloomLevels[i]*rest/255);
        unsigned wide=0; // 85*sqrt(rest), to the nearest
        while((wide+.5)*(wide+.5)<=85.*85.*rest)++wide;
        table[ratio]={static_cast<unsigned char>((16*taps+3)/6),static_cast<unsigned char>(wide)};
    }
    return table;
}();
inline constexpr std::array<std::array<unsigned short,2>,3> bloomBlurSizes{{{32,64},{16,32},{8,16}}}; // columns, rows of one eye
// Offsets of a blur's three taps, in texture units of one eye. A blur halves its
// source, so with whole pixels of it along the rows every source pixel counts
// the same wherever it falls; with the circle's own offsets there, the light of
// a four-pixel lamp changed twice as much as it moved. Across, the two side
// taps balance each other and follow the original's circle (half of it in the
// first blur), which breathes in the twilight. The middle triangle points the
// other way, for a rounder glow.
inline std::array<std::array<float,2>,3> bloomBlurTaps(unsigned blur,unsigned blurSize){
    const float columns=bloomBlurSizes[blur][0]*2.f,rows=bloomBlurSizes[blur][1]*2.f; // of the source
    const float ring=(blur?1.f:.5f)*float(blurSize)*(448.f/240.f)/6400.f*columns;
    const float turn=blur==1?-1.f:1.f;
    const float s=turn*.8660254f*std::hypot(ring,1.f)/columns,t=turn/rows;
    return {{{0,2*t},{s,-t},{-s,-t}}};
}
// The PICA's texture filter drops the fraction under 1/255 at every read (its
// combiners and blender round: A/B "folded", room 88), and the picture reaches
// the glow about 1.5 levels darker than the Mac's. A threshold two levels lower
// lets the same light through.
constexpr unsigned bloomPoint(unsigned point){return point>2?point-2:0;}
#if defined(DUSK_GAME_DIAGNOSTICS) || defined(DUSK_TEST_BLOOM_STACK)
// A diagnostic five-level path. Keep the desktop per-level gain and
// saturation points. The hardware blends three bilinear taps at a time.
inline constexpr auto bloomWeights=[]{
    std::array<std::array<unsigned char,3>,256> table{};
    for(unsigned r=0;r<256;++r){
        const auto sum=8*bloomTapWeight(r);
        for(unsigned i=0;i<3;++i)table[r][i]=static_cast<unsigned char>((sum+i)/3);
    }
    return table;
}();
struct BloomTrial {
    unsigned asked{},drawn{},fallback{};
    bool requested{},enabled{};
};
#if defined(DUSK_GAME_DIAGNOSTICS)
inline BloomTrial bloomTrial;
#endif
#endif
// The desktop Dusk filter quantizes eight taps at each of five scales,
// then adds successive levels with four different alpha weights. On a
// constant, unsaturated patch this recurrence is its linear gain. For
// a spatially varying patch this is a hypothesis to check on the LCD.
struct BloomGain {unsigned char multiplier,factor;};
inline constexpr auto bloomGains=[]{
    std::array<BloomGain,256> table{};
    for(unsigned ratio=0;ratio<256;++ratio){
        const unsigned taps=bloomTapWeight(ratio);
        const double g=taps*8.0/255.0;
        double gain=g;
        for(unsigned a:bloomLevels)gain=g*(1+a*gain/255);
        const unsigned scale=gain>8?4:gain>4?2:1;
        table[ratio]={static_cast<unsigned char>(gain*255/(4*scale)+.5),static_cast<unsigned char>(scale)};
    }
    return table;
}();
// Classic filter taps in GX image coordinates. Use the game's angle
// lookup table. The first tap is the identity and the other seven
// advance by the original 16-bit angle increment.
using BloomTaps=std::array<std::array<float,2>,8>;
template<class Cosine,class Sine>
inline BloomTaps classicBloomTaps(float radius,float inverseScale,Cosine cosine,Sine sine){
    BloomTaps taps{};
    for(unsigned i=1;i<taps.size();++i){
        const auto angle=std::uint16_t((i-1)*0x2492);
        taps[i]={(radius*cosine(angle))*inverseScale,radius*sine(angle)};
    }
    return taps;
}
// PICA texture axes are the inverted vertical and horizontal LCD axes.
// Horizontal displacement occupies half the UV span in a stereo pair.
inline std::array<float,2> bloomUvOffset(const std::array<float,2>& tap,bool pair){
    return {-tap[1],pair?-.5f*tap[0]:-tap[0]};
}
// Native bloom. The GameCube filter copies the EFB five times and blurs with
// eight TEV stages and eight texture coordinates. Here one draw keeps what is
// brighter than the threshold in a 64x128 target, read from the frame where it
// stands (native_frame_view.hpp), three small blurs spread it (bloomBlurs) and
// one bilinear quad adds the result over the frame. Everything stays on the
// GPU. The monochrome filter of the same original function (the frame's red
// channel times a colour, blended over the frame) and the heat haze draw the
// frame over itself: with them the transfer engine copies it into a texture.
// The original's filter and glow read its last capture of the frame, and the
// mist, the sun's flare and the scents are drawn after that one: they are seen,
// but do not glow. With any of them in the picture the pass comes in two parts:
// `source` in the capture's place makes the glow (and draws the haze), `finish`
// puts it over the finished frame.
enum class BloomPart:unsigned char {whole,source,finish};
struct BloomSettings {
    BloomPart part{};
    bool glow{};           // the bloom itself
    bool classic{};        // eight taps at each scale in the diagnostic path
    bool folded{};         // reuse the final combiner at the bright pass
    bool narrow{};         // diagnostics: only the 32x64 blur, its gain in the bright pass
    bool copied{};         // diagnostics: the frame read from a copy (A/B "inplace")
    unsigned point{};      // threshold, 0..255
    unsigned blurSize{};   // tap radius, original units (pixels * 16)
    unsigned blurRatio{};  // tap weight, 0..255 (eight taps in the original)
    unsigned mode{};       // 1 = screen blend, 0 = additive
    std::array<std::uint8_t,4> blend{}; // colour of the glow; alpha scales the frame under it
    std::array<std::uint8_t,4> mono{};  // monochrome filter colour; alpha 0 = no filter
    // Heat haze: the frame copy drawn back over the frame through a grid whose
    // texture coordinates sway (the original warps the copy with an indirect
    // texture, which the PICA does not have).
    unsigned haze{};        // opacity 0..255; 0 = no haze
    float hazeAmplitude{};  // largest shift, as a fraction of the screen
    unsigned hazePhase{};   // frame counter driving the sway
    // The screen's lines between a cutscene's bars: the game paints those over
    // the glow, the filter and the haze, so none of the three is drawn there.
    unsigned char top{},bottom{240};
    DepthOfField focus{};   // drawDepth2's pass, which has none of the others
    BloomTaps taps{};
};
// Only while the main framebuffer is the active target. False: nothing drawn.
// With the native draw queue the pass is a queued record once its surfaces
// exist (drawqueue::Kind::bloom): true then means it was queued.
bool drawBloom(const BloomSettings&);
// Whether a depth of field has anything to blur in this view, from the last
// pictures' depth (FocusReach). Game thread, once a picture before its pass.
bool focusReaches(const DepthOfField&,const FocusReach::Point& eye,const FocusReach::Point& center);
// The queued pass, run by the drawing thread (the queue's Runner::bloom).
bool runBloomJob(const void* settings,std::size_t bytes);
// drawBloom may queue (SD switch gx-bloom-job-off.txt keeps its old name);
// passes queued and queued passes that drew nothing.
void setBloomJobs(bool on);
void bloomJobStatistics(std::uint64_t& queued,std::uint64_t& failed);
}
