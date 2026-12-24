#include "../native/actor_lights.hpp"
#include "../native/channel_default.hpp"
#include <cassert>

struct Lamp {
    int intensity{};
    int* getLightInfo(){return &intensity;}
};
struct Rig {Lamp mLightObj;Lamp mLights[6];};
struct Block {
    struct RGB {unsigned char r,g,b;} ambient{8,10,30};
    Lamp* lights[8]{};
    auto* getAmbColor(unsigned){return &ambient;}
    auto* getLight(unsigned slot){return lights[slot];}
    Block* getColorBlock(){return this;}
    struct Fog {float mStartZ,mEndZ;RGB mColor;unsigned mType;};
    Fog* getFog(){return nullptr;}
    unsigned getMaterialNum(){return 1;}
    auto* getMaterialNodePointer(unsigned){return this;}
};

int main(){
    using namespace dusk::pica;
    ActorFog fog;ActorLights<int> lights;
    fog.requested=true;fog.watchLights=true;
    Rig left{{54},{}},right{{33},{}};
    left.mLights[5].intensity=41;
    Lamp held{66};
    Block material;
    material.lights[0]=&left.mLightObj;
    material.lights[1]=&held;
    material.lights[2]=&held;
    material.lights[7]=&left.mLights[5];
    fog.remember(71,&left,&material,31);
    lights.remember(fog,71,&left,&material,left);
    material.lights[0]=&right.mLightObj;
    material.ambient={11,12,13};
    fog.remember(71,&right,&material,32);
    lights.remember(fog,71,&right,&material,right);
    auto& a=*fog.lookup(72,&left,&material,0);
    auto& b=*fog.lookup(72,&right,&material,0);
    left.mLightObj.intensity=left.mLights[5].intensity=0;
    int live=33;
    assert(lights.choose(fog,a,0,0,live)==33&&fog.lightChanges==1);
    fog.restoreLights=true;
    assert(lights.choose(fog,a,0,0,live)==54&&lights.choose(fog,a,0,7,live)==41);
    assert(lights.choose(fog,a,0,1,live)==33&&lights.choose(fog,a,0,2,live)==33);
    assert(lights.choose(fog,b,0,0,live)==33&&lights.choose(fog,b,0,7,live)==33);
    assert(live==33&&fog.lightChanges==3&&fog.comparedLights==4);
    std::array<float,3> ambient{};
    lights.applyAmbient(fog,a,0,ambient);assert(ambient[0]==8.f*(1.f/255)&&ambient[2]==30.f*(1.f/255));
    lights.applyAmbient(fog,b,0,ambient);assert(ambient[0]==11.f*(1.f/255)&&ambient[2]==13.f*(1.f/255));
    assert(fog.ambientChanges==2&&!fog.lookup(73,&left,&material,0));
    struct Attr {unsigned attr,type;};
    Attr present[]={{9,3},{11,2},{255,0}},absent[]={{9,2},{11,0},{255,0}},bad[32]{};
    ChannelDefault c;
    assert(c.missing(absent,11,255)&&!c.missing(present,11,255)&&!c.missing(bad,11,255));
    struct Inputs {unsigned channelColor=0x7fffffff,channelMask=2;} u;
    c.apply(u);assert(c.absent==1&&!c.applied&&u.channelMask==2&&u.channelColor==0x7fffffff);
    c.enabled=true;c.apply(u);
    assert(c.absent==2&&c.applied==1&&u.channelMask==3&&u.channelColor==0x7f000000);
}
