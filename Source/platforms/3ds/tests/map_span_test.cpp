#include "map_span.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <random>
#include <cmath>

int main(){
    std::mt19937 g(237);
    unsigned checked=0;
    for(unsigned k=0;k<60000;++k){
        const int width=k%2?144:216;
        float x[3],y[3],dx[3],dy[3];
        bool owns[3];
        for(unsigned i=0;i<3;++i){
            x[i]=(int(g()%8192)-2048)/16.f;
            y[i]=(int(g()%8192)-2048)/16.f;
        }
        const int scan=g()%width;
        if(k%5==0)y[0]=y[1]=scan+.5f;
        if(k%7==0)x[0]=x[1]=(g()%width)+.5f;
        if(k%11==0)y[2]=std::nextafter(y[1],float(width));
        if(k%13==0)x[2]=std::nextafter(x[0],-1.f);
        if(k%17==0)x[2]=1e12f;
        if(k%19==0)y[0]=-1e8f;
        if(k%23==0){x[0]=.5f;x[1]=width-.5f;y[0]=.5f;y[1]=width-.5f;}
        for(unsigned i=0;i<3;++i){
            int a=(i+1)%3,b=(i+2)%3;
            dx[i]=x[b]-x[a];dy[i]=y[b]-y[a];
            owns[i]=dy[i]>0 || (dy[i]==0 && dx[i]<0);
        }
        const int start=int(g()%(width/2)),end=width-int(g()%(width/2));
        for(float cy:{scan+.5f,y[0],y[1],y[2]}){
            const auto span=dusk::native::map_span::clip(start,end,cy,x,y,dx,dy,owns);
            assert(span.begin>=start && span.begin<=span.end && span.end<=end);
            for(int i=start;i<end;++i){
                const float cx=i+.5f;
                bool inside=true;
                for(int e=0;e<3 && inside;++e){
                    const auto a=(e+1)%3;
                    const float w=dx[e]*(cy-y[a])-dy[e]*(cx-x[a]);
                    inside=w>0.f || (w==0.f && owns[e]);
                }
                assert(inside==(i>=span.begin&&i<span.end));
                ++checked;
            }
        }
    }
    std::printf("PASS %u individual map pixel tests across 240000 scan lines\n",checked);
}
