#pragma once
// The depth of field of the original's drawDepth2 for the PICA. The passes
// are native_screen_pass_ctru.cpp blurBackground and coverBackground.
#include <algorithm>
#include <array>
namespace dusk::native {
struct DepthOfField {
    int shift{-255};               // drawDepth2's alpha constant; -255 and below: none
    bool nearSide{};               // its inverted blend: the near side blurred, the far one sharp
    unsigned char top{},bottom{240}; // the screen's lines between the bars of a cutscene
    constexpr bool on()const{return shift>-255&&top<bottom;}
};
// The original reads the depth buffer as a texture. Where the upper byte of a
// pixel's depth is 0xff the blurred picture covers it at 4*(lower byte+shift)
// over 255, elsewhere at 4*shift. The pass does the same (coverBackground).
// Before it, and still on side B of the A/B "inplace", screen quads stood in
// the depth buffer, and the depth test kept each to what lies behind it. They
// follow the ramp in steps of a third of full opacity or less, each half way
// between two steps; the first and the last opacity are the original's own. 42
// pictures of steps 43, 52 and 78 were 0.61 levels from the Mac's with them and
// are 0.50 now (2.37 without a depth of field).
struct FocusPlane {
    float depth{};      // as the depth buffer holds it, 1 near and 0 far; below 0: everywhere
    unsigned opacity{}; // of this quad, over 255
};
struct FocusPlanes {
    std::array<FocusPlane,4> plane{};
    unsigned count{};
};
constexpr FocusPlanes focusPlanes(const DepthOfField& focus){
    FocusPlanes out;
    const int nearest=std::clamp(4*focus.shift,0,255),farthest=std::clamp(4*(focus.shift+255),0,255);
    const int steps=(farthest-nearest+84)/85;
    const auto opacity=[&](int step){return nearest+float(farthest-nearest)*step/steps;};
    // The depth, in the original's 65,536 steps of it, half way up a step.
    const auto depth=[&](int step){return (focus.shift+255.5f-(opacity(step-1)+opacity(step))/8)/65536;};
    float sharp=1; // what the quads so far leave of the picture under them
    const auto cover=[&](float at,float wanted){
        const unsigned a=unsigned(255*(1-(1-wanted/255)/sharp)+.5f);
        if(!a)return;
        out.plane[out.count++]={at,a};
        sharp*=1-a/255.f;
    };
    if(focus.nearSide){
        cover(-1,255-farthest);
        for(int step=steps;step>0;--step)cover(depth(step),255-opacity(step-1));
    }else{
        cover(-1,nearest);
        for(int step=1;step<=steps;++step)cover(depth(step),opacity(step));
    }
    return out;
}
// The strength can be on with nothing far enough to blur: 1,314 pictures of
// story step 34, 294 of them over 31.5 ms of GPU without this pass. So the
// finished depth of every picture that asked for the pass is looked at, first
// all of its columns and then a tenth of them in turn, and the pass stays out
// while those looks found nothing as far as its opacity begins. They are a
// picture old: a cut or a quick turn of the camera starts them again.
class FocusReach {
public:
    static constexpr unsigned turns=10;
    unsigned first{},step{1}; // the columns to look at next: this one and every step-th after it
    using Point=std::array<float,3>;
    constexpr void look(float depth){
        if(step==1)farthest.fill(depth);
        else farthest[first]=depth;
        step=turns;first=(first+1)%turns;
    }
    constexpr void forget(){farthest.fill(0);first=0;step=1;}
    constexpr bool reaches(const DepthOfField& focus,const Point& from,const Point& to){
        if(moved(from,to))forget();
        if(focus.nearSide||focus.shift>0)return true; // something of it at every depth
        // A tenth more: what was seen is a picture old.
        return *std::min_element(farthest.begin(),farthest.end())<=(255+focus.shift)/65536.f*1.1f;
    }
private:
    std::array<float,turns> farthest{}; // 0, the end of the depth, while not looked at
    Point eye{},gaze{};
    // More than 200 units since the last picture (Epona at full speed makes 146
    // in two ticks) or 10 degrees.
    constexpr bool moved(const Point& from,const Point& to){
        float step=0,length=0,last=0,both=0;
        for(unsigned i=0;i<3;++i){
            const float ahead=to[i]-from[i];
            step+=(from[i]-eye[i])*(from[i]-eye[i]);
            length+=ahead*ahead;last+=gaze[i]*gaze[i];both+=ahead*gaze[i];
            eye[i]=from[i];gaze[i]=ahead;
        }
        return step>200*200||both<=0||both*both<.97f*length*last;
    }
};
// The blurred picture is the Mac's: the averages of 16 by 16 pixels, 15 by 25
// for an eye, that its three halvings of the half-size frame leave, drawn back
// with linear filtering. The Mac's eight taps of 32/255 make 256/255 of the
// light, four times over; the first three taps here weigh that. The two levels
// are what the PICA's texture filter loses (it drops the fraction of a level,
// four times here).
inline constexpr std::array<unsigned,3> focusWeights{86,86,87};
inline constexpr unsigned focusLift=2;
}
