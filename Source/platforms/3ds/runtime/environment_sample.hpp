#pragma once

// Read from the same camera checkpoint on the test console and in Metal.
// No frame counter, palette or RNG state is advanced here.
namespace dusk::native {
inline unsigned sampledTick{};
#if defined(DUSK_GAME_DIAGNOSTICS)
inline bool traceEnvironment = false;
#endif
template<class Scene, class Sink>
inline void sampleEnvironment(unsigned tick, const Scene& s, Sink write) {
    sampledTick=tick;
    const auto& bg = s.bg_amb_col[0];
    const auto& actor = s.actor_amb_col;
    const auto& fog = s.fog_col;
    const auto& sky = s.vrbox_sky_col;
    write("DLENV %u %u %u %u %u %u %u %d %u %.8g %.8g %.8g %.8g "
          "%d %d %d %d %d %d %d %d %d %d %d %d\n",
          tick, unsigned(s.PrevCol), unsigned(s.UseCol), unsigned(s.mColpatWeather),
          unsigned(s.mFogDensity), unsigned(s.mContrastFlag), unsigned(s.mMoyaMode),
          int(s.mMoyaCount), unsigned(s.camera_water_in_status), double(s.pat_ratio),
          double(s.mFogNear), double(s.mFogFar), double(s.now_allcol_ratio),
          int(bg.r), int(bg.g), int(bg.b), int(actor.r), int(actor.g), int(actor.b),
          int(fog.r), int(fog.g), int(fog.b), int(sky.r), int(sky.g), int(sky.b));
}

// The background packet for a room uses its own environment. Capture
// the values at the material boundary, including rooms drawn behind
// the current one. A part of -1 is a shared background packet.
template<class Environment,class Sink>
inline void sampleBackground(int room,int part,const Environment& s,unsigned total,
                             unsigned visible,unsigned mask,Sink write){
    if(!sampledTick)return;
    write("DLROOM %u %d %d %.8g %.8g %d %d %d %d %d %d %u %u %u\n",
          sampledTick,room,part,double(s.mFogStartZ),double(s.mFogEndZ),
          int(s.FogCol.r),int(s.FogCol.g),int(s.FogCol.b),
          int(s.AmbCol.r),int(s.AmbCol.g),int(s.AmbCol.b),total,visible,mask);
}

template<class Data,class Environment,class Sink>
inline void sampleRoomModel(int room,int part,Data* model,const Environment& s,Sink write){
    if(!model||!sampledTick)return;
    const unsigned total=model->getShapeNum();
    unsigned visible=0,mask=0;
    for(unsigned n=0;n<total;++n){
        auto* shape=model->getShapeNodePointer(n);
        if(!shape||shape->checkFlag(1))continue;
        ++visible;
        if(n<32)mask|=1u<<n;
    }
    sampleBackground(room,part,s,total,visible,mask,write);
}
}
