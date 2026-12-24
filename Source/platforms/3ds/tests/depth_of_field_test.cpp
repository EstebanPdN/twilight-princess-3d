// The depth of field (native_depth_of_field.hpp) against drawDepth2's combiner
// stages, at every depth and every constant: the quads in the depth buffer of
// the A/B "inplace", and where the opacity begins.
#include "../runtime/native_depth_of_field.hpp"
#include <cassert>
#include <cmath>
using namespace dusk::native;
namespace {
// Stages 0 and 1 of drawDepth2 for a word of the PICA's depth buffer (24 bits,
// the largest nearest), which holds the original's the other way round: the
// opacity of the blurred picture over 255, before its two blends.
int original(int depth,int shift){
    const int word=0xffffff-depth,upper=word>>16,lower=word>>8&255;
    return std::clamp(4*((upper==255?lower:0)+shift),0,255);
}
// The same after the quads.
double quads(const FocusPlanes& planes,double depth,bool nearSide){
    double sharp=1;
    for(unsigned n=0;n<planes.count;++n){
        const auto& plane=planes.plane[n];
        if(plane.depth<0||(nearSide?plane.depth<depth:plane.depth>depth))sharp*=1-plane.opacity/255.;
    }
    return 255*(1-sharp);
}
void everyDepth(){
    for(const bool nearSide:{false,true})for(int shift=-254;shift<=255;++shift){
        const DepthOfField focus{shift,nearSide};
        assert(focus.on());
        const auto planes=focusPlanes(focus);
        const auto want=[&](int depth){const int a=original(depth,shift);return nearSide?255-a:a;};
        const int nearest=want(0xffffff),farthest=want(0),range=std::abs(farthest-nearest),steps=(range+84)/85;
        assert(planes.count<=unsigned(steps)+(nearest&&farthest?1:0)&&planes.count<=planes.plane.size());
        // Both ends as the original has them, so a fade has no steps in the sky.
        assert(std::abs(quads(planes,0,nearSide)-farthest)<=1);
        assert(std::abs(quads(planes,1,nearSide)-nearest)<=1);
        // Between them half a step at most; the original itself moves in fours.
        const double bound=steps?range/(2.*steps)+2.5:1;
        for(int word=0;word<300*256;word+=32)
            assert(std::abs(quads(planes,word/double(0xffffff),nearSide)-want(word))<=bound);
        // The quads go on from the side where the picture stays sharpest.
        for(unsigned n=1;n<planes.count;++n){
            const float a=planes.plane[n-1].depth,b=planes.plane[n].depth;
            assert(b>0&&b<1&&(a<0||(nearSide?a<b:a>b)));
        }
    }
}
void offAndUsual(){
    assert(!DepthOfField{}.on());
    assert((!DepthOfField{-180,false,120,120}.on()));
    // An actor right before the camera: three quads, the last one opaque.
    const auto planes=focusPlanes({-180});
    assert(planes.count==3&&planes.plane[2].opacity==255);
    // Where they stand with the near plane at 1 and the far one out of sight.
    const auto distance=[&](unsigned n){return 1/planes.plane[n].depth;};
    assert(distance(0)>1000&&distance(0)<1020&&distance(1)>1480&&distance(1)<1510&&distance(2)>2880&&distance(2)<2990);
    // Only just switched on: one thin quad.
    assert(focusPlanes({-250}).count==1);
}
// The pass stays out only where it would cover nothing, and after a look.
void reach(){
    const FocusReach::Point eye{100,200,300},center{100,200,900};
    for(int shift=-254;shift<=255;++shift){
        const DepthOfField focus{shift};
        const int begins=(255+shift)*256; // the first depth from the eye on with none of the blurred picture
        if(shift<=0)assert(original(begins,shift)==0&&original(begins-1,shift)==4);
        const float first=begins/float(1<<24);
        FocusReach seen;
        // Nothing is known: all the columns at once, then a tenth in turn.
        assert(seen.reaches(focus,eye,center)&&seen.first==0&&seen.step==1);
        seen.look(1);
        if(shift>0){assert(seen.reaches(focus,eye,center));continue;} // some of it at every depth
        unsigned looked=0;
        for(unsigned n=0;n<FocusReach::turns;++n){
            assert(!seen.reaches(focus,eye,center)&&seen.step==FocusReach::turns);
            looked|=1u<<seen.first;
            seen.look(1);
        }
        assert(looked==(1u<<FocusReach::turns)-1);
        // One look that far counts until its columns are looked at again.
        seen.look(first);
        for(unsigned n=1;n<FocusReach::turns;++n){assert(seen.reaches(focus,eye,center));seen.look(1);}
        assert(seen.reaches(focus,eye,center));
        seen.look(1);
        assert(!seen.reaches(focus,eye,center));
        // The first look counts until all of them are.
        seen.forget();
        seen.look(first);
        for(unsigned n=0;n<FocusReach::turns;++n){assert(seen.reaches(focus,eye,center));seen.look(1);}
        assert(!seen.reaches(focus,eye,center));
        // The strength of this picture decides, not that of the looks.
        seen.look(first*1.2f);
        assert(!seen.reaches(focus,eye,center));
        if(shift<-180)assert(seen.reaches({shift+60},eye,center));
        // The camera goes on and turns a little; a cut, a turn round; the near side.
        for(unsigned n=0;n<FocusReach::turns;++n)seen.look(1);
        assert(!seen.reaches(focus,{246,200,300},{246,220,900}));
        assert(seen.reaches(focus,{246,200,700},{246,220,1300}));
        seen.look(1);
        assert(!seen.reaches(focus,{246,200,700},{246,220,1300}));
        assert(seen.reaches(focus,{246,200,700},{246,220,100}));
        seen.look(1);
        assert(!seen.reaches(focus,{246,200,700},{246,220,100}));
        assert(seen.reaches({shift,true},{246,200,700},{246,220,100}));
    }
}
void light(){
    double mac=1;
    for(unsigned pass=0;pass<4;++pass)mac*=8*32/255.;
    assert(std::abs((focusWeights[0]+focusWeights[1]+focusWeights[2])/255.-mac)<2e-4);
}
}
int main(){
    everyDepth();
    offAndUsual();
    reach();
    light();
}
