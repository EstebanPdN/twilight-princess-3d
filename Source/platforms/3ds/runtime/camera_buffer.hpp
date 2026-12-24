#pragma once
#include <cstddef>
#include <cstdlib>
#include <cstring>

namespace dusk::native {
// A single raw LCD snapshot. Never retain a borrowed display address past swap.
struct CameraBuffer {
    static constexpr unsigned capacity=400*240*3;
    unsigned char* data{};
    char path[192]{};
    unsigned bytes{};
    int columns{};
    int mode=-1;
    unsigned saved{},flushed{};
    CameraBuffer()=default;
    CameraBuffer(const CameraBuffer&)=delete;
    CameraBuffer& operator=(const CameraBuffer&)=delete;
    bool configure(int requested,int width=400){
        if(data||requested<0||requested>1||(width!=400&&width!=320))return false;
        // Control and candidate have exactly the same memory reservation.
        data=static_cast<unsigned char*>(std::malloc(width*240*3));
        if(!data)return false;
        columns=width;
        mode=requested;
        return true;
    }
    bool defer(const char* name,int width,int bpp,const unsigned char* pixels){
        if(mode!=1||!data||bytes||!name||!*name||std::strlen(name)>=sizeof(path)||
           width!=columns||(bpp!=2&&bpp!=3)||!pixels)return false;
        std::memcpy(path,name,std::strlen(name)+1);
        std::memcpy(data,pixels,columns*240*bpp);
        bytes=unsigned(bpp);++saved;
        return true;
    }
    template<class Sink>bool flush(Sink write){
        if(!bytes)return true;
        const bool ok=write(path,data,columns,int(bytes));
        bytes=0;
        if(ok)++flushed;
        return ok;
    }
    void release(){
        std::free(data);data=nullptr;bytes=0;columns=0;mode=-1;
        saved=flushed=0;
    }
};
#if defined(DUSK_GAME_DIAGNOSTICS)
inline CameraBuffer cameraBuffer;
#endif
}
