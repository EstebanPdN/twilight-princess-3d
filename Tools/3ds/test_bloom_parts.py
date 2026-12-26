#!/usr/bin/env python3
"""What the original draws after its last frame capture is seen but does not glow.

Its filter and glow read that capture (mDoGph_gInf_c::bloom_c::draw); the mist,
the sun's flare, the scents and the water pillar (dComIfGd_drawIndScreen) mostly
come after it. The native pass reads the frame where it stands, so where they
are drawn it takes its light first and puts it on afterwards. In the fire of the
Goron Mines (D_MN04B room 51) their glow burnt the picture white.

1. The painter's own text between its second capture and the glow, compiled
   against stand-ins that note the order.
2. The real pass on a software PICA: Source/platforms/3ds/tests/bloom_parts_test.cpp.
Each has planted faults that must be found.
"""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
NATIVE = ROOT / 'Source/platforms/3ds'
PAINTER = ROOT / 'Source/src/m_Do/m_Do_graphic.cpp'
PASS = NATIVE / 'runtime/native_screen_pass_ctru.cpp'
DEVKITPRO = Path(os.environ.get('DEVKITPRO') or next(
    (p for p in (Path.home() / 'devkitpro', Path('/opt/devkitpro')) if p.is_dir()), '/opt/devkitpro'))

ORDER = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using u8=unsigned char;using f32=float;using Mtx=f32[3][4];using Mtx44=f32[4][4];
constexpr int FB_WIDTH=608,FB_HEIGHT=448,TRUE=1;
static std::vector<std::string> events;static const char* stageName;static void* packet;
struct Camera {struct {Mtx44 projMtx;Mtx viewMtx;} view;};static Camera camera;static Camera* camera_p=&camera;static int camera_id,draw_info;
struct view_port_class {f32 x,y,width,height,near_z,far_z;struct {} scissor;};static view_port_class port;static view_port_class* view_port=&port;
struct GXColor {u8 r,g,b,a;};struct cXyz {cXyz(f32,f32,f32){}static cXyz Zero;};cXyz cXyz::Zero{0,0,0};
struct Bloom {u8 enable;GXColor mono;u8 getEnable(){return enable;}GXColor* getMonoColor(){return &mono;}};static Bloom bloom;
struct mDoGph_gInf_c {static Bloom* getBloom(){return &bloom;}};
struct {int camera_water_in_status,is_blure;} g_env_light;struct {struct {int field_0x30d;} navy;} g_kankyoHIO;
struct {template<class T>void setViewMtx(T&&){}void reinitGX(){}} j3dSys;
struct List {void* mpBuffer[1];};static List late;
static List* dComIfGd_getOpaListIndScreen(){late.mpBuffer[0]=packet;return &late;}
static const char* dComIfGp_getStartStageName(){return stageName;}
static int dComIfGp_getCameraZoomForcus(int){return 0;}
static bool fapGmHIO_getParticle(){return true;}static int dKy_darkworld_check(){return 0;}static f32 AREG_F(int){return 0;}
template<class... A>static void publishNativeSceneCamera(A&&...){}
template<class... A>static void C_MTXPerspective(A&&...){}
template<class... A>static void cMtx_lookAt(A&&...){}
namespace dnport {template<class... A>void viewport(A&&...){}template<class... A>void projection(A&&...){}}
namespace dusk::native {enum class BloomPart {whole,source,finish};}
static void note(const char* what){events.push_back(what);}
template<class... A>static void retry_captue_frame(A&&...){note("capture");}
static void drawNativeBloom(dusk::native::BloomPart p){note(p==dusk::native::BloomPart::whole?"whole":p==dusk::native::BloomPart::source?"source":"finish");}
static void dComIfGd_drawOpaListInvisible(){note("invisible");}static void dComIfGd_drawXluListInvisible(){}
static void dComIfGp_particle_drawScreen(int*){note("particles");}
static void dComIfGd_drawIndScreen(){if(packet)note("mist");}static void dComIfGd_drawXluList2DScreen(){note("screen models");}
#define DEBUG 0
#define TARGET_PC 1
#define DUSK_TARGET_3DS 1
#define DUSK_PICA_GAME_DRAW 1
#define DUSK_GX_ONLY(statement)
#define DUSK_GX_PORT(gx,native) native
#define GX_DEBUG_GROUP(name,...) name(__VA_ARGS__)
static void paint(){
PAINTER
}
static int where(const char* what){int at=-1;for(unsigned n=0;n<events.size();++n)if(events[n]==what)at=int(n);return at;}
int main(){
    int split=0,cases=0;
    for(const char* stage:{"D_MN04B","F_SP121","F_SP124","D_MN08"})for(int water:{0,1})for(int mist:{0,1})for(int filter:{0,1,2}){
        stageName=stage;g_env_light.camera_water_in_status=water;packet=mist?&late:nullptr;bloom={u8(filter==1),{255,255,255,u8(filter==2?96:0)}};
        events.clear();paint();++cases;
        const bool parts=where("source")>=0;split+=parts;
        assert(parts?where("whole")<0&&where("finish")==int(events.size())-1:where("finish")<0&&where("whole")==int(events.size())-1);
        // The mist glows where it is in the original's last capture, and only there.
        if(mist&&filter)assert((where("mist")<where("capture"))==(where("mist")<(parts?where("source"):where("whole"))));
        if(!mist)assert(!parts); // nothing drawn late: the one pass
    }
    assert(split);
    std::printf("Painter: %d cases, %d in two parts.\n",cases,split);
}
'''


def painter_part():
    text = PAINTER.read_text()
    begin = text.index('retry_captue_frame(', text.index('GX_DEBUG_GROUP(dComIfGp_particle_drawDarkworld'))
    end = text.index('#endif', text.index('GX_DEBUG_GROUP(mDoGph_gInf_c::getBloom()->draw);', begin))
    return text[begin:end + len('#endif')]


def change(text, old, new):
    if text.count(old) != 1:
        raise SystemExit(f'the text a planted fault changes is not there once: {old}')
    return text.replace(old, new)


def run(command, folder, expected=True):
    result = subprocess.run([str(x) for x in command], cwd=folder, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=600)
    if (result.returncode == 0) != expected:
        raise SystemExit(result.stdout[-4000:] or f'a planted fault passed: {command}')
    return result.stdout


def main():
    compiler = shutil.which('clang++')
    if not compiler:
        raise SystemExit('clang++ unavailable')
    with tempfile.TemporaryDirectory(prefix='dusk-bloom-') as folder:
        temp = Path(folder)

        def order(name, part, expected=True):
            source = temp / f'{name}.cpp'
            source.write_text(ORDER.replace('PAINTER', part))
            run([compiler, '-std=c++20', '-w', source, '-o', temp / name], temp)
            return run([temp / name], temp, expected)

        part = painter_part()
        print(order('order', part), end='')
        for name, old, new in (
                ('never', 'mpBuffer[0] != NULL', 'mpBuffer[0] == camera_p'),
                ('water', '!g_env_light.camera_water_in_status &&\n', '\n'),
                ('desert', 'strcmp(stage, "F_SP124") != 0 &&', ''),
                ('palace', '&& strcmp(stage, "D_MN08") != 0', '')):
            order('order-' + name, change(part, old, new), False)

        # The pass and its headers, beside a stereo.hpp the test switches.
        code = temp / 'pass'
        code.mkdir()
        for name in ('native_framebuffer.hpp', 'native_bloom.hpp', 'native_depth_of_field.hpp', 'native_frame_view.hpp', 'native_queue.hpp',
                     'native_queue_sync.hpp', 'movie_gpu.hpp', 'gpu_sync.hpp', 'gpu_canary.hpp', 'ctru_abi.hpp', 'stereo_math.hpp', 'shadow_gpu_tags.h'):
            shutil.copy(NATIVE / 'runtime' / name, code)
        (code / 'stereo.hpp').write_text('''#pragma once
namespace dusk::native::stereo {
inline void* pairMemory{};
inline bool frameActive(){return pairMemory!=nullptr;}
inline void* pairColor(){return pairMemory;}
struct SecondEyeHold {SecondEyeHold(){}};
}
''')
        (code / '3ds.h').write_text('''#pragma once
#include <cstddef>
#include <cstdint>
#include <3ds/types.h>
#include <3ds/result.h>
#include <3ds/gpu/enums.h>
extern "C" {
#include <3ds/gpu/shbin.h>
#include <3ds/gpu/shaderProgram.h>
typedef enum {GFX_TOP,GFX_BOTTOM} gfxScreen_t;
typedef enum {GFX_LEFT,GFX_RIGHT} gfx3dSide_t;
void* linearMemAlign(size_t,size_t);void linearFree(void*);
Result GSPGPU_FlushDataCache(const void*,u32);
}
#define GX_BUFFER_DIM(w,h) (((h)<<16)|((w)&0xFFFF))
''')

        def picture(name, text, flags=(), expected=True):
            source = code / f'{name}.cpp'
            source.write_text(text)
            run([compiler, '-std=c++20', '-O2', '-w', *flags, f'-DPASS="{source}"', '-I', code, '-I', DEVKITPRO / 'libctru/include',
                 NATIVE / 'tests/bloom_parts_test.cpp', '-o', temp / name], temp)
            return run([temp / name], temp, expected)

        text = PASS.read_text()
        print(picture('play', text), end='')
        picture('diag', text, ['-DDUSK_GAME_DIAGNOSTICS=1'])
        for name, old, new in (
                ('forgotten', 'bloom.taken=early&&okay;', ''),
                ('twice', 'if(okay&&settings.glow&&!together&&!early){', 'if(okay&&settings.glow&&!together){'),
                ('again', '(!late&&(copied||settings.haze', '((copied||settings.haze'),
                ('scale', '(scaled(255-settings.mono[3])<<24)', '(u32(255-settings.mono[3])<<24)')):
            picture('pass-' + name, change(text, old, new), expected=False)
    print('Bloom parts: 8 planted faults found.')


if __name__ == '__main__':
    main()
