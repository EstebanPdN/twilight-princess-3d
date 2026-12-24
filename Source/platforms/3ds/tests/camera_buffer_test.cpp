#include "camera_buffer.hpp"
#include <cassert>
#include <string>
#include <vector>

int main(){
    dusk::native::CameraBuffer buffer;
    std::vector<unsigned char> original(buffer.capacity);
    for(unsigned i=0;i<original.size();++i)original[i]=static_cast<unsigned char>(i*37u);
    const char* path="zone/shot1.bmp";
    assert(!buffer.configure(-1));
    assert(buffer.configure(0));
    assert(!buffer.defer(path,400,3,original.data()));
    buffer.release();
    assert(buffer.configure(1));
    assert(!buffer.configure(1));
    assert(!buffer.defer(path,320,3,original.data()));
    assert(!buffer.defer(path,400,4,original.data()));
    assert(!buffer.defer(std::string(192,'x').c_str(),400,3,original.data()));
    assert(!buffer.defer(path,400,3,nullptr));
    for(int bpp:{2,3}){
        auto pixels=original;
        std::string local=path;
        assert(buffer.defer(local.c_str(),400,bpp,pixels.data()));
        local[0]='X';
        std::fill(pixels.begin(),pixels.end(),0);
        assert(!buffer.defer(path,400,bpp,pixels.data()));
        assert(buffer.flush([&](const char* p,const unsigned char* b,int w,int n){
            return std::strcmp(p,path)==0&&w==400&&n==bpp&&!std::memcmp(b,original.data(),w*240*n);
        }));
        assert(buffer.flush([](auto...){return false;}));
    }
    assert(buffer.defer(path,400,3,original.data()));
    assert(!buffer.flush([](auto...){return false;}));
    assert(buffer.saved==3&&buffer.flushed==2);
    buffer.release();
    assert(!buffer.data&&!buffer.bytes);
    assert(!buffer.configure(1,404));
    assert(buffer.configure(1,320));
    assert(!buffer.defer(path,400,3,original.data()));
    assert(buffer.defer(path,320,2,original.data()));
    assert(buffer.flush([&](const char*,const unsigned char* b,int w,int n){
        return w==320&&n==2&&!std::memcmp(b,original.data(),320*240*2);
    }));
    buffer.release();
}
