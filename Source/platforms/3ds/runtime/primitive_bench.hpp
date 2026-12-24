#pragma once
// Primitive bench (diagnostic builds): what the basic operations
// of the draw path cost on this console, measured at start-up on the game
// thread before the game takes the memory. The producer and the drawing
// side were timed per part (about 41 µs a model slot on
// core 0, 63-74 µs a draw on core 2), but not why a part costs what it does:
// memory traffic, the comparisons, the clock reads or the system calls.
// Each line is the best of five rounds, in nanoseconds an operation:
//   DLBENCH tick       one svcGetSystemTick (every lap timer reads it)
//   DLBENCH copy       memcpy of 1 KiB: warm (both in the data cache),
//                      into memory not cached (a 4 MiB walk), out of it;
//                      for the libc heap and the linear heap
//   DLBENCH lines      a long copy's loop (memory_arm.S), 1 KiB into memory
//                      not cached: from the start of a line, the same with the
//                      destination preloaded too, and 16 bytes behind a line;
//                      then memset of 1 KiB of it
//   DLBENCH small      memcpy of 0, 16, 48 and 192 bytes, memset of 32 and
//                      192, memcmp of 16 equal ones: most calls of a draw
//   DLBENCH compare    memcmp of 512 equal bytes (sectionsOf's kind)
//   DLBENCH record     a typical lit model slot (5 joints, 3 point lights,
//                      fog, material, two samplers, a UV transform):
//                      sectionsOf, pack into a warm buffer, pack into a walk
//                      of uncached memory (the draw queue's case), unpack,
//                      the reusable record's reset; and its packed bytes
//   DLBENCH flush      GSPGPU_FlushDataCache of 256 B, 4 KiB and 64 KiB
//   DLBENCH mtx        a 3x4 matrix product (the joint table's compose)
// Nothing is kept: the buffers are freed before the game starts.
#include "../native/packed_uniforms.hpp"
#include <3ds.h>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>

extern "C" void OSReport(const char*,...);

namespace dusk::native::primitive_bench {
inline void clobber(){asm volatile("":::"memory");}
// Nanoseconds an operation, best of five rounds of `n` calls of f(i).
template<class F> unsigned best(unsigned n,F&& f){
    u64 least=~0ull;
    for(unsigned round=0;round<5;++round){
        clobber();
        const u64 begin=svcGetSystemTick();
        for(unsigned i=0;i<n;++i)f(i);
        clobber();
        least=std::min<u64>(least,svcGetSystemTick()-begin);
    }
    return unsigned(least*1000000000ull/SYSCLOCK_ARM11/n);
}
// 1 KiB in the steps of a long copy in memory_arm.S; `preload` asks for the
// lines it is about to write as well.
template<bool preload> inline void copyLines(void* to,const void* from){
    int left=1024;
    asm volatile(".p2align 5\n1: pld [%1,#64]\n .if %c3\n pld [%0,#64]\n .else\n nop\n .endif\n"
                 " ldmia %1!,{r3,r4,r5,r6}\n ldmia %1!,{r7,r8,r9,ip}\n subs %2,%2,#32\n"
                 " stmia %0!,{r3,r4,r5,r6}\n stmia %0!,{r7,r8,r9,ip}\n bhi 1b"
                 :"+r"(to),"+r"(from),"+r"(left):"i"(preload):"r3","r4","r5","r6","r7","r8","r9","ip","cc","memory");
}
// A lit model slot as the producer leaves it for pack (values only need to
// differ from the default record where a real slot's do).
inline void typicalSlot(pica::DrawUniforms& u){
    u.palette.count=5;
    for(unsigned r=0;r<15;++r){
        for(unsigned c=0;c<4;++c){u.palette.position[r][c]=0.25f*float(r+1)+0.125f*float(c);u.palette.normal[r][c]=c<3?0.5f-0.03f*float(r):0.f;}
    }
    for(unsigned r=0;r<4;++r)for(unsigned c=0;c<4;++c)u.viewProjection[r][c]=r==c?1.5f:0.01f*float(r+c);
    u.lit=true;u.ambient={0.3f,0.3f,0.35f};
    u.pointCount=3;
    for(unsigned i=0;i<3;++i){auto& p=u.points[i];p.position={100.f*float(i),20.f,-300.f};p.color={0.8f,0.7f,0.6f};p.falloff={1.f,0.001f,0.f};}
    u.linearFog.supplied=u.linearFog.enabled=true;u.linearFog.start=500.f;u.linearFog.end=4000.f;u.linearFog.color=0xff808080u;
    u.material.colors[0]=0xffffffffu;u.material.colors[1]=0x80402010u;u.material.suppliedMask=3;
    u.samplers[0].wrapS=u.samplers[0].wrapT=pica::Wrap::repeat;u.samplers[1].wrapS=pica::Wrap::repeat;u.samplerMask=3;
    u.uvTransforms[0].rows={{{2.f,0.f,0.f},{0.f,2.f,0.f}}};
}
// The log lines; about 0.3 s at start-up.
inline void run(){
    constexpr std::size_t walk=4u<<20,chunk=1024;
    alignas(32) static std::uint8_t warmA[chunk],warmB[chunk];
    std::memset(warmA,1,chunk);std::memset(warmB,2,chunk);
    const unsigned tick=best(4096,[](unsigned){static volatile u64 sink;sink=svcGetSystemTick();});
    OSReport("DLBENCH tick %u\n",tick);
    const unsigned warm=best(2048,[&](unsigned i){std::memcpy(i&1?warmA:warmB,i&1?warmB:warmA,chunk);clobber();});
    struct Heap {const char* name;std::uint8_t* base;bool linear;};
    Heap heaps[2]{{"libc",static_cast<std::uint8_t*>(std::malloc(walk)),false},
                  {"linear",static_cast<std::uint8_t*>(linearAlloc(walk)),true}};
    for(auto& h:heaps){
        if(!h.base){OSReport("DLBENCH copy %s none (no 4 MiB)\n",h.name);continue;}
        std::memset(h.base,3,walk);
        // 4096 chunks of 1 KiB: each round leaves the data cache and the L2
        // (2 MiB) with the other end of the walk.
        const unsigned into=best(walk/chunk,[&](unsigned i){std::memcpy(h.base+std::size_t(i)*chunk,warmA,chunk);clobber();});
        const unsigned outOf=best(walk/chunk,[&](unsigned i){std::memcpy(warmB,h.base+std::size_t(i)*chunk,chunk);clobber();});
        OSReport("DLBENCH copy %s warm %u into %u out %u\n",h.name,warm,into,outOf);
    }
    if(heaps[0].base){
        auto* lines=reinterpret_cast<std::uint8_t*>((reinterpret_cast<std::uintptr_t>(heaps[0].base)+31)&~std::uintptr_t(31));
        const unsigned n=walk/chunk-1;
        const unsigned whole=best(n,[&](unsigned i){copyLines<false>(lines+std::size_t(i)*chunk,warmA);});
        const unsigned preloaded=best(n,[&](unsigned i){copyLines<true>(lines+std::size_t(i)*chunk,warmA);});
        const unsigned behind=best(n-1,[&](unsigned i){copyLines<false>(lines+std::size_t(i)*chunk+16,warmA);});
        const unsigned clear=best(n,[&](unsigned i){std::memset(lines+std::size_t(i)*chunk,0,chunk);clobber();});
        OSReport("DLBENCH lines whole %u preloaded %u behind %u clear %u\n",whole,preloaded,behind,clear);
    }
    {
        static volatile int sink;
        const auto opaque=[](std::size_t n){asm("":"+r"(n));return n;};   // or the compiler writes the copy itself
        const auto copy=[&](std::size_t n){n=opaque(n);return best(4096,[&](unsigned i){std::memcpy(warmA+(i&3)*192,warmB+(i&3)*192,n);clobber();});};
        const auto set=[&](std::size_t n){n=opaque(n);return best(4096,[&](unsigned i){std::memset(warmA+(i&3)*192,0,n);clobber();});};
        const unsigned c0=copy(0),c16=copy(16),c48=copy(48),c192=copy(192),s32=set(32),s192=set(192);
        std::memcpy(warmA,warmB,16);
        const std::size_t few=opaque(16);
        const unsigned same=best(4096,[&](unsigned){sink=std::memcmp(warmA,warmB,few);});
        OSReport("DLBENCH small copy %u %u %u %u set %u %u compare %u\n",c0,c16,c48,c192,s32,s192,same);
    }
    {
        alignas(32) static std::uint8_t a[512],b[512];std::memset(a,7,sizeof a);std::memset(b,7,sizeof b);
        static volatile int sink;
        const unsigned equal=best(4096,[&](unsigned){sink=std::memcmp(a,b,sizeof a);});
        OSReport("DLBENCH compare %u\n",equal);
    }
    {
        static pica::DrawUniforms slot;std::memcpy(static_cast<void*>(&slot),&pica::packed::defaultRecord,sizeof slot);
        typicalSlot(slot);
        static volatile std::uint32_t sink;
        const unsigned sections=best(2048,[&](unsigned){sink=pica::packed::sectionsOf(slot);});
        alignas(8) static std::byte packedSlot[pica::packed::maxBytes];
        std::uint32_t present=0;
        const std::size_t bytes=pica::packed::pack(slot,packedSlot,sizeof packedSlot,&present);
        const unsigned packWarm=best(2048,[&](unsigned){sink=std::uint32_t(pica::packed::pack(slot,packedSlot,sizeof packedSlot));});
        unsigned packCold=0;
        if(heaps[1].base||heaps[0].base){
            auto* base=heaps[1].base?heaps[1].base:heaps[0].base;
            const std::size_t step=(bytes+63)/64*64,slots=walk/step;
            packCold=best(unsigned(slots),[&](unsigned i){sink=std::uint32_t(pica::packed::pack(slot,reinterpret_cast<std::byte*>(base+std::size_t(i)*step),step));});
        }
        static pica::DrawUniforms out;std::memcpy(static_cast<void*>(&out),&pica::packed::defaultRecord,sizeof out);
        pica::packed::Dirty dirty{};
        const unsigned unpack=best(2048,[&](unsigned){sink=std::uint32_t(pica::packed::unpack(packedSlot,bytes,out,dirty));});
        static pica::packed::Workspace space;
        const unsigned reset=best(2048,[&](unsigned){auto& u=space.fresh();typicalSlot(u);space.packed(present);clobber();});
        OSReport("DLBENCH record bytes %u sections %u pack %u cold %u unpack %u reset+fill %u\n",unsigned(bytes),sections,packWarm,packCold,unpack,reset);
    }
    if(heaps[1].base){
        auto* base=heaps[1].base;
        const unsigned small=best(64,[&](unsigned i){(void)GSPGPU_FlushDataCache(base+std::size_t(i)*4096,256);});
        const unsigned page=best(64,[&](unsigned i){(void)GSPGPU_FlushDataCache(base+std::size_t(i)*4096,4096);});
        const unsigned large=best(16,[&](unsigned i){(void)GSPGPU_FlushDataCache(base+std::size_t(i)*65536,65536);});
        OSReport("DLBENCH flush 256 %u 4096 %u 65536 %u\n",small,page,large);
    }
    {
        static float a[3][4],b[3][4],c[3][4];
        for(unsigned r=0;r<3;++r)for(unsigned k=0;k<4;++k){a[r][k]=0.1f*float(r+k);b[r][k]=0.2f*float(r*k+1);}
        const unsigned product=best(4096,[&](unsigned){
            for(unsigned r=0;r<3;++r)for(unsigned k=0;k<4;++k)
                c[r][k]=a[r][0]*b[0][k]+a[r][1]*b[1][k]+a[r][2]*b[2][k]+(k==3?a[r][3]:0.f);
            clobber();});
        OSReport("DLBENCH mtx %u\n",product);
    }
    if(heaps[0].base)std::free(heaps[0].base);
    if(heaps[1].base)linearFree(heaps[1].base);
}
}
