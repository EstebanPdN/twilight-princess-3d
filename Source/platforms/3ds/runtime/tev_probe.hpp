#pragma once
// What the console's colour combiners make of given programs (Tools/3ds/
// tev_probe.py prepares the cells and reads the answer). Test builds only, and
// only with tev-probe.txt among the options: it runs once before the renderer
// exists, with a Citro3D of its own that is closed again.
//
// A picture is 16 by 32 cells of 8x8 pixels. Each cell is one square of one
// vertex colour and one texel per unit through the program of the world's
// draws, with the six stages' registers written as the cell has them.
#include <3ds.h>
#include <citro3d.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "../native/contracts.hpp"

extern const unsigned char native_fast_rigid_projective_shader[];
extern const unsigned int native_fast_rigid_projective_shader_size;

namespace dusk::native::tev_probe {
struct Cell {
    std::uint32_t stages[6][5]; // source, operand, combiner, colour, scale
    std::uint32_t update,buffer,primary,texels[3];
};
static_assert(sizeof(Cell)==144);
struct Vertex {float position[3],normal[3],uv[3][2];std::uint32_t colour,bones,weights;};
static_assert(sizeof(Vertex)==pica::vertexLoaderBytes());
inline constexpr unsigned columns=16,rows=32,batch=columns*rows,texels=256*128;

inline void run(void(*log)(const char*),void(*writeOut)()){
    if(auto* asked=std::fopen("sdmc:/3ds/zeldatp/tev-probe.txt","rb"))std::fclose(asked);else return;
    char line[192];
    std::uint32_t head[4]{};
    auto* file=std::fopen("sdmc:/3ds/forge.test/tev-probe.bin","rb");
    if(!file||std::fread(head,1,sizeof head,file)!=sizeof head||head[0]!=0x56455444||!head[1]||head[1]%batch){
        if(file)std::fclose(file);
        log("DLTEV no cells on the card\n");return;
    }
    if(!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE)){std::fclose(file);log("DLTEV no Citro3D\n");return;}
    auto* target=C3D_RenderTargetCreate(columns*8,rows*8,GPU_RB_RGBA8,C3D_DEPTHTYPE(-1));
    auto* cells=static_cast<Cell*>(linearAlloc(batch*sizeof(Cell)));
    auto* vertices=static_cast<Vertex*>(linearAlloc(batch*4*sizeof(Vertex)));
    auto* pixels=static_cast<std::uint32_t*>(linearMemAlign(batch*64*4,128));
    C3D_Tex images[3]{};bool ready=target&&cells&&vertices&&pixels;
    for(auto& t:images){
        ready=ready&&C3D_TexInit(&t,256,128,GPU_RGBA8);
        if(ready)C3D_TexSetFilter(&t,GPU_NEAREST,GPU_NEAREST);
    }
    auto* binary=DVLB_ParseFile(reinterpret_cast<u32*>(const_cast<unsigned char*>(native_fast_rigid_projective_shader)),native_fast_rigid_projective_shader_size);
    // Stays for good: Citro3D keeps the program bound last over C3D_Fini, and
    // reads it when the renderer binds its first one.
    static shaderProgram_s program;shaderProgramInit(&program);
    ready=ready&&binary&&R_SUCCEEDED(shaderProgramSetVsh(&program,&binary->DVLE[0]));
    for(unsigned at=0;ready&&at<head[1];at+=batch){
        if(std::fread(cells,1,batch*sizeof(Cell),file)!=batch*sizeof(Cell)){log("DLTEV the list of cells ends early\n");break;}
        for(unsigned n=0;n<batch;++n){
            const Cell& c=cells[n];
            const unsigned tx=n%32,ty=n/32;
            // The first row of tiles in memory is the texture's top (v = 1).
            for(unsigned unit=0;unit<3;++unit){
                const std::uint32_t v=c.texels[unit],swapped=__builtin_bswap32(v);
                auto* to=static_cast<std::uint32_t*>(images[unit].data)+((15-ty)*32+tx)*64;
                for(unsigned k=0;k<64;++k)to[k]=swapped;
            }
            const float u=(float(tx)*8+4)/256,v=(float(ty)*8+4)/128;
            const float x=float(n%columns),y=float(n/columns);
            for(unsigned k=0;k<4;++k){
                Vertex& o=vertices[n*4+k];o={};
                o.position[0]=(x+float(k&1))/columns*2-1;o.position[1]=(y+float(k>>1))/rows*2-1;o.position[2]=-.5f;
                for(auto& unit:o.uv){unit[0]=u;unit[1]=v;}
                o.colour=c.primary;o.weights=255;
            }
        }
        for(auto& t:images)C3D_TexFlush(&t);
        GSPGPU_FlushDataCache(vertices,batch*4*sizeof(Vertex));
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C3D_RenderTargetClear(target,C3D_CLEAR_COLOR,0,0);
        C3D_FrameDrawOn(target);
        C3D_BindProgram(&program);
        auto* attributes=C3D_GetAttrInfo();AttrInfo_Init(attributes);
        for(const auto& l:pica::vertexLoaders)AttrInfo_AddLoader(attributes,l.input,GPU_FORMATS(l.format),l.components);
        auto* buffers=C3D_GetBufInfo();BufInfo_Init(buffers);
        BufInfo_Add(buffers,vertices,sizeof(Vertex),int(pica::vertexLoaders.size()),0x76543210);
        const auto row=[](int id,float x,float y,float z,float w){C3D_FVUnifSet(GPU_VERTEX_SHADER,id,x,y,z,w);};
        for(int base:{0,48}){row(base,1,0,0,0);row(base+1,0,1,0,0);row(base+2,0,0,1,0);}
        row(51,0,0,0,1);
        C3D_CullFace(GPU_CULL_NONE);C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);C3D_AlphaTest(false,GPU_ALWAYS,0);
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ZERO,GPU_ONE,GPU_ZERO);
        for(int k=0;k<3;++k)C3D_TexBind(k,&images[k]);
        for(int k=0;k<6;++k)C3D_TexEnvInit(C3D_GetTexEnv(k));
        // Everything Citro3D holds goes out with this one; the cells' own
        // registers follow it and stay as written.
        C3D_DrawArrays(GPU_TRIANGLE_STRIP,0,4);
        static constexpr u32 stages[6]{GPUREG_TEXENV0_SOURCE,GPUREG_TEXENV1_SOURCE,GPUREG_TEXENV2_SOURCE,GPUREG_TEXENV3_SOURCE,GPUREG_TEXENV4_SOURCE,GPUREG_TEXENV5_SOURCE};
        for(unsigned n=0;n<batch;++n){
            for(unsigned k=0;k<6;++k)GPUCMD_AddIncrementalWrites(stages[k],cells[n].stages[k],5);
            GPUCMD_AddWrite(GPUREG_TEXENV_UPDATE_BUFFER,cells[n].update);
            GPUCMD_AddWrite(GPUREG_TEXENV_BUFFER_COLOR,cells[n].buffer);
            C3D_DrawArrays(GPU_TRIANGLE_STRIP,int(n*4),4);
        }
        C3D_FrameEnd(0);
        // A picture takes a few milliseconds. One that does not end in two
        // seconds would stop the game in Citro3D's own waits, before any guard
        // runs: the log says so and the process ends.
        bool over=false;
        for(unsigned n=0;n<1000&&!over;++n){
            if(C3D_FrameBegin(C3D_FRAME_NONBLOCK)){C3D_FrameEnd(0);over=true;}
            else svcSleepThread(2000000);
        }
        if(!over){log("DLTEV the GPU does not end the picture: process exit\n");svcExitProcess();}
        C3D_SyncTextureCopy(
            static_cast<u32*>(target->frameBuf.colorBuf),0,static_cast<u32*>(static_cast<void*>(pixels)),0,batch*64*4,8);
        GSPGPU_InvalidateDataCache(pixels,batch*64*4);
        // Tiles as they lie in memory; pixel (4,4) of each.
        for(unsigned n=0;n<batch;n+=16){
            int used=std::snprintf(line,sizeof line,"DLTEV %u",at+n);
            for(unsigned k=0;k<16;++k)used+=std::snprintf(line+used,sizeof line-unsigned(used)," %08lx",static_cast<unsigned long>(pixels[(n+k)*64+48]));
            std::snprintf(line+used,sizeof line-unsigned(used),"\n");
            log(line);
        }
        writeOut();
    }
    if(!ready)log("DLTEV no memory for the cells\n");
    std::fclose(file);
    for(auto& t:images)if(t.data)C3D_TexDelete(&t);
    if(target)C3D_RenderTargetDelete(target);
    linearFree(pixels);linearFree(vertices);linearFree(cells);
    C3D_Fini();
    log("DLTEV done\n");
}
}
