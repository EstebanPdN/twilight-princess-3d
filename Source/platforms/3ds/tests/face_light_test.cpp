#include "../native/face_light.hpp"
#include "../native/face_source.hpp"
#include <cassert>
#include <cmath>

using namespace dusk::pica;
int main(){
    using namespace face_light;
    static_assert(enabled(skin|9) && !enabled(other|9) && !enabled(skin|other) && !enabled(9));
    using portrait::Pigment;
    auto skinImage=[](std::string_view name,bool lids=true){
        const auto p=portrait::pigment(name);
        return p==Pigment::skin || (lids&&p==Pigment::lid);
    };
    assert(skinImage("al_face2_32") && skinImage("al_face_060928") && skinImage("midona_hiface_s3tc_128"));
    assert(!skinImage("yeria_faceemboss") && !skinImage("zelr_faceshadow") && !skinImage("water_surface"));
    assert(skinImage("MOI_FACE") && skinImage("al_eye.1") && skinImage("kolin_face"));
    assert(!skinImage("al_eye.1",false) && skinImage("moi_face",false));
    assert(!skinImage("al_eyeball") && !skinImage("moi_eye_Hlight") && !skinImage("moi_eye_shade"));
    assert(!skinImage("eye_kage01") && !skinImage("surface") && !skinImage("mask_eye.1a"));
    DrawUniforms raw{};
    raw.lit=true;raw.channelMask=3;raw.pointCount=3;raw.ambient={.075f,.082f,.086f};
    raw.points[0].position={20.f,30.f,400.f};raw.points[0].color={.07f,.04f,.02f};
    raw.points[1].position={65868.f,34236.f,37153.f};
    raw.points[1].color={.427f,.243f,.145f};
    raw.points[2].position={-58026.f,666.f,-55107.f};
    raw.points[2].color={.067f,.082f,.110f};
    raw.points[1].falloff[2]=raw.points[2].falloff[2]=1.00137e-13f;
    raw.alphaLit=true;raw.alphaAmbient=82;raw.points[2].alpha=.7f;
    auto u=raw;
    assert(apply(u));
    for(unsigned i=0;i<3;++i){
        assert(u.ambient[i]>raw.ambient[i] && u.ambient[i]<=raw.ambient[i]+.1f);
        const float delta=u.ambient[i]+u.points[1].color[i]-raw.ambient[i]-raw.points[1].color[i];
        assert(std::fabs(delta-(raw.points[1].color[0]-raw.points[1].color[i])*.2f/3.f)<.00001f);
        assert(u.points[i].alpha==raw.points[i].alpha && u.points[i].position==raw.points[i].position);
    }
    assert(u.alphaAmbient==raw.alphaAmbient);
    auto reversed=raw;std::swap(reversed.points[1],reversed.points[2]);
    assert(apply(reversed)&&reversed.ambient==u.ambient);
    auto unchanged=[](DrawUniforms v){
        const auto copy=v;
        assert(!apply(v) && v.ambient==copy.ambient);
        for(unsigned i=0;i<v.pointCount;++i)assert(v.points[i].color==copy.points[i].color);
    };
    u=raw;u.lit=false;unchanged(u);
    u=raw;u.channelMask=8;unchanged(u);
    u=raw;u.points[2].color=u.points[1].color;unchanged(u);
    u=raw;u.points[2].angle={-1,2,0};unchanged(u);
    u=raw;u.points[1].falloff[2]=.00001f;unchanged(u);
    u=raw;u.points[1].position={30,40,50};unchanged(u);
    u=raw;u.ambient={.8f,.6f,.5f};unchanged(u);
}
