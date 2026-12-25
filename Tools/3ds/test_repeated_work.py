#!/usr/bin/env python3
"""Host property test: work the game thread no longer repeats gives what the original's way gives.

This runner cuts the game's own text and builds the programs tests/repeated_work_*_test.cpp with it.
Each runs the text as the 3DS compiles it against the original's text, or against a plain model of
the old way, on the same random worlds (fixed xorshift seeds). Planted faults in the text must be
caught. The topics:
  text    a button prompt's text, asked for on every tick (d_meter2_info.cpp getStringKanji);
  plants  the sway matrices of the plants on screen, and a room's draws collected in one walk
          (d_grass.inc, d_flower.inc);
  measure a room shape's size on the screen by the measure in use alone (d_native_lod.h);
  joints  the joints of an unseen actor that nothing reads (logic.txt jointmask, culljoints and
          hiddenmidna, m_Do_ext.cpp), with the joint callbacks of the enemies and villagers culljoints
          takes, and Midna's;
  joints_verify  the same in the rule's verify mode alone, which must see a wrong whole calculation;
  particles  the scale, alpha, colour and texture steps of the particles on a tick that draws
          nothing, and the particles of an emitter calculated in one loop: the game's whole JParticle
          library, compiled for this computer;
  particledraw  a group's particles as native draws, on the same library: emitters that share a record
          and a record's environment colours, against each emitter drawn alone (JPAResource.cpp, JPANative.cpp);
  leaves  the leaves, feathers and bones lit by the scene, held and drawn together (d_particle.cpp,
          JPANative.cpp holdLeaf), against the original's two drawings of each through GX;
  searches  the searches of every process for actors of a few names (f_pc_executor.cpp
          fpcEx_SearchNamed), on the game's own layers;
  shadows  the floor under a model shadow: the collision walk that asks for a polygon's plane before
          it makes its corners (d_bg_w_kcol.cpp), and the cut to the caster's tile (d_drawlist.cpp);
  spores  the tick of the spores of the twilight and the palace (d_kankyo_rain.cpp dKyr_housi_move);
  sporedraw  their drawing as records the vertex unit builds the corners of (kyrDrawSpores), against
          the loop that makes four corners for each (dKyr_drawHousi);
  clouds  the clouds of the sky with a cloud's share worked out once for its layers, and those around
          the camera left before their corners are made (d_kankyo_rain.cpp drawVrkumo);
  blades  a collision mesh that turns while no check can read it (d_bg_w.cpp, d_a_obj_fan.cpp);
  mist    the dark mist's particles that only sway and fall, moved in runs (logic.txt mistlane,
          d_a_kytag12.cpp), and the random numbers they draw in one call (c_math.cpp);
  snow    the blowing snow's flakes that fall or fade, moved in runs (logic.txt snowlane,
          d_a_kytag13.cpp), and the random numbers they draw in fours (c_math.cpp);
  snowdraw  the drawing of the snow with its flakes asked by their centre first (logic.txt snowdraw,
          d_kankyo_rain.cpp KyrSnowflakes), against the loop that tests every quad's corners;
  walks   the walks over the collision objects by a list of their boxes (d_bg_s.cpp), against the
          original's over all 256 slots, with the game's own mesh code, queries and actor corrections;
  walks_verify  the same in the rule's verify mode alone, which must see a wrong walk;
  bones   the walk over a model's joints that puts back only what something reads (J3DJoint.cpp);
  pose    the pose of an animated model with less work (logic.txt posework): the curves
          (J3DAnimation.cpp), the matrix of a joint (J3DJoint.cpp), the skins (J3DMtxBuffer.cpp) and the
          quaternions a morph makes when a blend asks for them (m_Do_ext.cpp);
  pose_verify  the same in the rule's verify mode alone, which must see a wrong pose;
  values  the light, fog, colour and warp values of a native draw, read from the live material by
          short ways for the usual ones (J3DModel.cpp nativeGameParameters);
  rooms   the lights an actor's models take from its room, one answer for all the actors in it
          (logic.txt actorlights, d_kankyo.cpp dKy_setLight_nowroom_actor);
  rooms_verify  the same in the rule's verify mode alone, which must see a wrong answer;
  pushes  the pairs of push colliders whose boxes are apart (logic.txt ccbox, c_cc_s.cpp);
  chains  the chains of a locked door left alone while they are at rest (logic.txt chainrest,
          d_a_obj_keyhole.cpp), through hits, touches and the whole unlock;
  shop    the lures, rods and boards of Hena's fishing shop left alone while they rest (logic.txt
          shoprest, d_a_mg_fshop.cpp), with boards chosen, tilted and played; and the weeds in its
          tank (logic.txt weeds), with fish that swim by and weeds that lean any way;
  lines   ropes, reins, hair, threads and weeds sent to the drawing core as the points they go through
          (logic.txt lines, m_Do_ext.cpp, native/lines.hpp), against the strips the game made of them;
  hooks   the fish that ask whether one of them is on a hook (logic.txt fishhook, d_a_mg_fish.cpp
          pl_check), against the original's walk over every process;
  doors   the events of a door that waits, kept while nothing they come from changes (logic.txt
          doorevents, d_a_door_shutter.cpp makeEventId), with the game's own manager of events.

  python3 -I Tools/3ds/test_repeated_work.py [topic ...] [--part K/N] [--runs N] [--no-mutants]
"""
import argparse
import hashlib
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / 'Source'
TESTS = SOURCE / 'platforms/3ds/tests'
# -ffp-contract=off: the ARM11 VFPv2 has no fused multiply-add, so neither may the host.
FLAGS = ['-std=c++20', '-ffp-contract=off', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
         '-Wno-unused-parameter', '-Wno-unused-variable', '-Wno-missing-field-initializers', '-I', str(TESTS),
         '-I', str(SOURCE / 'platforms/3ds/native'), '-I', str(SOURCE / 'include')]

# Topics that run the game's own library and not a model of it: {topic: (sources, flags)}. The
# sources are compiled as they are, with the 3DS configuration's macros; those with the change are
# cuts named .cpp. What only a draw calls stays unresolved, since the tests call no draw.
AURORA = SOURCE / 'extern/aurora'
JSYSTEM = SOURCE / 'libs/JSystem/src'
GAME_FLAGS = ['-w', '-ffp-contract=off', '-fno-strict-aliasing', '-DTARGET_PC=1', '-DDUSK_TARGET_3DS=1', '-DDUSK_PICA_GAME_DRAW=1',
              '-DMTX_USE_PS=1', '-DAVOID_UB=1', '-DVERSION=0',
              *(f'-I{SOURCE / path}' for path in ('extern/aurora/include', 'include', 'libs/JSystem/include',
                                                  'extern/aurora/include/dolphin', 'sdk/include', 'src'))]
GAME_CXX_FLAGS = ['-std=gnu++20', *GAME_FLAGS, '-include', str(AURORA / 'include/dolphin/types.h'), '-include', str(SOURCE / 'include/global.h')]
LIBRARIES = {'particles': [
    *(JSYSTEM / f'JParticle/JPA{name}.cpp' for name in (
        'BaseShape', 'ChildShape', 'DynamicsBlock', 'Emitter', 'ExTexShape', 'ExtraShape', 'FieldBlock', 'KeyBlock', 'Math',
        'Native', 'Particle', 'ResourceLoader', 'ResourceManager', 'Texture')),
    JSYSTEM / 'JMath/JMATrigonometric.cpp', JSYSTEM / 'JMath/JMath.cpp', JSYSTEM / 'JSupport/JSUList.cpp',
    AURORA / 'lib/dolphin/mtx/mtx.c', AURORA / 'lib/dolphin/mtx/mtxvec.c', AURORA / 'lib/dolphin/mtx/vec.c'],
    'searches': [
    *(SOURCE / f'src/SSystem/SComponent/c_{name}.cpp' for name in ('list', 'list_iter', 'node', 'node_iter', 'tag', 'tag_iter', 'tree', 'tree_iter')),
    *(SOURCE / f'src/f_pc/f_pc_layer_{name}.cpp' for name in ('iter', 'tag'))],
    'shadows': [
    *(SOURCE / f'src/SSystem/SComponent/c_{name}.cpp' for name in ('bg_s_chk', 'bg_s_shdw_draw', 'm3d', 'm3d_g_aab', 'm3d_g_pla', 'xyz')),
    *(SOURCE / f'src/d/d_bg_{name}.cpp' for name in ('pc', 'plc', 'w_base')), SOURCE / 'src/helpers/offset_ptr.cpp',
    JSYSTEM / 'JMath/JMATrigonometric.cpp', AURORA / 'lib/dolphin/mtx/mtx.c', AURORA / 'lib/dolphin/mtx/mtxvec.c', AURORA / 'lib/dolphin/mtx/vec.c'],
    'blades': [
    *(SOURCE / f'src/SSystem/SComponent/c_{name}.cpp' for name in ('bg_w', 'm3d', 'm3d_g_aab', 'm3d_g_pla', 'xyz')),
    SOURCE / 'src/d/d_bg_w_base.cpp', SOURCE / 'src/helpers/offset_ptr.cpp',
    JSYSTEM / 'JMath/JMATrigonometric.cpp', AURORA / 'lib/dolphin/mtx/mtx.c', AURORA / 'lib/dolphin/mtx/mtxvec.c', AURORA / 'lib/dolphin/mtx/vec.c'],
    'spores': [JSYSTEM / 'JMath/JMATrigonometric.cpp', SOURCE / 'src/SSystem/SComponent/c_xyz.cpp',
               *(AURORA / f'lib/dolphin/mtx/{name}.c' for name in ('mtx', 'mtxvec', 'vec'))],
    'mist': [
    *(SOURCE / f'src/SSystem/SComponent/c_{name}.cpp' for name in ('lib', 'm3d', 'xyz')),
    JSYSTEM / 'JMath/JMATrigonometric.cpp', AURORA / 'lib/dolphin/mtx/vec.c'],
    'walks': [
    *(SOURCE / f'src/SSystem/SComponent/c_{name}.cpp' for name in (
        'bg_s_chk', 'bg_s_gnd_chk', 'bg_s_lin_chk', 'bg_s_poly_info', 'bg_s_shdw_draw', 'bg_w', 'm2d', 'm3d', 'm3d_g_aab', 'm3d_g_cir',
        'm3d_g_cyl', 'm3d_g_lin', 'm3d_g_pla', 'm3d_g_sph', 'm3d_g_tri', 'math', 'xyz')),
    *(SOURCE / f'src/d/d_bg_{name}.cpp' for name in (
        'pc', 'plc', 's_acch', 's_capt_poly', 's_chk', 's_gnd_chk', 's_grp_pass_chk', 's_lin_chk', 's_poly_pass_chk', 's_roof_chk', 's_sph_chk',
        's_spl_grp_chk', 's_wtr_chk', 'w_base', 'w_kcol')), SOURCE / 'src/helpers/offset_ptr.cpp',
    JSYSTEM / 'JMath/JMATrigonometric.cpp', AURORA / 'lib/dolphin/mtx/mtx.c', AURORA / 'lib/dolphin/mtx/mtxvec.c', AURORA / 'lib/dolphin/mtx/vec.c']}
LIBRARIES['particledraw'] = [JSYSTEM / 'JParticle/JPAEmitterManager.cpp', *(path for path in LIBRARIES['particles'] if path.name != 'JPANative.cpp')]
LIBRARIES['leaves'] = [*LIBRARIES['particledraw'], SOURCE / 'src/SSystem/SComponent/c_xyz.cpp']
LIBRARIES['sporedraw'] = LIBRARIES['snowdraw'] = LIBRARIES['clouds'] = LIBRARIES['lines'] = LIBRARIES['spores']
LIBRARIES['walks_verify'] = LIBRARIES['walks']
LIBRARIES['bones'] = [JSYSTEM / 'J3DGraphBase/J3DTransform.cpp', JSYSTEM / 'JMath/JMath.cpp', JSYSTEM / 'JMath/JMATrigonometric.cpp',
                      AURORA / 'lib/dolphin/mtx/mtx.c', AURORA / 'lib/dolphin/mtx/mtxvec.c', AURORA / 'lib/dolphin/mtx/vec.c']
LIBRARIES['pose'] = [*LIBRARIES['bones'], JSYSTEM / 'J3DGraphAnimator/J3DJointTree.cpp', *(SOURCE / f'src/SSystem/SComponent/c_{name}.cpp' for name in ('lib', 'm3d', 'xyz'))]
LIBRARIES['pose_verify'] = LIBRARIES['pose']
LIBRARIES['pushes'] = [
    *(SOURCE / f'src/SSystem/SComponent/c_{name}.cpp' for name in (
        'cc_d', 'm3d', 'm3d_g_aab', 'm3d_g_cps', 'm3d_g_cyl', 'm3d_g_lin', 'm3d_g_pla', 'm3d_g_sph', 'm3d_g_tri', 'm3d_g_vtx', 'xyz')),
    *(SOURCE / f'src/d/d_cc_{name}.cpp' for name in ('d', 'mass_s')),
    JSYSTEM / 'JMath/JMATrigonometric.cpp', AURORA / 'lib/dolphin/mtx/mtx.c', AURORA / 'lib/dolphin/mtx/mtxvec.c', AURORA / 'lib/dolphin/mtx/vec.c']
LIBRARIES['chains'] = [
    *(SOURCE / f'src/SSystem/SComponent/c_{name}.cpp' for name in (
        'cc_d', 'lib', 'm3d', 'm3d_g_aab', 'm3d_g_cps', 'm3d_g_cyl', 'm3d_g_lin', 'm3d_g_pla', 'm3d_g_sph', 'm3d_g_tri', 'm3d_g_vtx', 'math', 'sxyz', 'xyz')),
    SOURCE / 'src/d/d_cc_d.cpp', SOURCE / 'src/m_Do/m_Do_mtx.cpp', JSYSTEM / 'JMath/JMATrigonometric.cpp', JSYSTEM / 'JMath/JMath.cpp',
    AURORA / 'lib/dolphin/mtx/mtx.c', AURORA / 'lib/dolphin/mtx/mtxvec.c', AURORA / 'lib/dolphin/mtx/vec.c']

LIBRARIES['shop'] = [
    *(SOURCE / f'src/SSystem/SComponent/c_{name}.cpp' for name in (
        'bg_s_chk', 'bg_s_gnd_chk', 'bg_s_lin_chk', 'bg_s_poly_info', 'bg_w', 'lib', 'm3d', 'm3d_g_aab', 'm3d_g_lin', 'm3d_g_pla', 'math', 'sxyz', 'xyz')),
    *(SOURCE / f'src/d/d_bg_{name}.cpp' for name in ('pc', 'plc', 's_chk', 's_gnd_chk', 's_grp_pass_chk', 's_lin_chk', 's_poly_pass_chk', 'w', 'w_base')),
    SOURCE / 'src/helpers/offset_ptr.cpp', SOURCE / 'src/m_Do/m_Do_mtx.cpp', JSYSTEM / 'JMath/JMATrigonometric.cpp', JSYSTEM / 'JMath/JMath.cpp',
    AURORA / 'lib/dolphin/mtx/mtx.c', AURORA / 'lib/dolphin/mtx/mtxvec.c', AURORA / 'lib/dolphin/mtx/vec.c']

LIBRARIES['snow'] = [
    *(SOURCE / f'src/SSystem/SComponent/c_{name}.cpp' for name in ('bg_s_chk', 'bg_s_gnd_chk', 'bg_s_poly_info', 'lib', 'm3d', 'm3d_g_lin', 'xyz')),
    *(SOURCE / f'src/d/d_bg_{name}.cpp' for name in ('s_chk', 's_gnd_chk', 's_grp_pass_chk', 's_poly_pass_chk')),
    SOURCE / 'src/m_Do/m_Do_mtx.cpp', JSYSTEM / 'JMath/JMATrigonometric.cpp', JSYSTEM / 'JMath/JMath.cpp',
    AURORA / 'lib/dolphin/mtx/mtx.c', AURORA / 'lib/dolphin/mtx/mtxvec.c', AURORA / 'lib/dolphin/mtx/vec.c']


LIBRARIES['hooks'] = LIBRARIES['spores']
LIBRARIES['doors'] = [SOURCE / 'src/helpers/string.cpp']
LIBRARIES['values'] = [*(JSYSTEM / f'J3DGraphBase/J3D{name}.cpp' for name in ('MatBlock', 'Material', 'Packet', 'Struct', 'Sys', 'Tevs', 'Transform')),
                       JSYSTEM / 'JSupport/JSUList.cpp', *LIBRARIES['bones'][1:]]
LIBRARIES['rooms'] = [*(SOURCE / f'src/SSystem/SComponent/c_{name}.cpp' for name in ('m3d', 'math')), JSYSTEM / 'J3DGraphBase/J3DStruct.cpp', *LIBRARIES['spores']]
LIBRARIES['rooms_verify'] = LIBRARIES['rooms']


def read(path):
    return (SOURCE / path).read_text()


def between(text, first, last, inclusive=True):
    """The text from `first` (which must be unique) to the next `last`."""
    if text.count(first) != 1:
        raise SystemExit(f'expected one {first!r}, found {text.count(first)}')
    start = text.index(first)
    end = text.find(last, start)
    if end < 0:
        raise SystemExit(f'{last!r} not found after {first!r}')
    return text[start:end + len(last) if inclusive else end] + '\n'


def function(text, signature):
    return between(text, signature, '\n}\n')


def cut_text():
    return {'cut_kanji.inc': function(read('src/d/d_meter2_info.cpp'), 'void dMeter2Info_c::getStringKanji(')}


def cut_plants():
    grass, flower = read('src/d/actor/d_grass.inc'), read('src/d/actor/d_flower.inc')
    runs = (between(grass, '#if defined(DUSK_PICA_GAME_DRAW)\n#include', '\n#else\nvoid dGrass_packet_c::draw() {', False) +
            '#endif\n' + between(flower, '#if defined(DUSK_PICA_GAME_DRAW)\nstatic unsigned flowerMesh(',
                                 '\n#else\nvoid dFlower_packet_c::draw() {', False) + '#endif\n')
    return {
        'cut_sway.inc': between(grass, '#if defined(DUSK_TARGET_3DS)\n// Only update() reads a sway matrix', '#endif\n') +
                        function(grass, 'void dGrass_packet_c::update() {') + function(flower, 'void dFlower_packet_c::update() {'),
        'cut_runs.inc': '#define DUSK_PICA_GAME_DRAW 1\n' + re.sub(r'^#include .*\n', '', runs, flags=re.M) + '#undef DUSK_PICA_GAME_DRAW\n',
    }


def cut_measure():
    lod = read('include/d/d_native_lod.h')
    return {'cut_measure.inc': function(lod, 'inline bool tooSmall(const Mtx mtx, const Vec& center') +
                               function(lod, 'inline bool roomShapeTooSmall(')}


# The reviewed enemies with joint callbacks: their class, and the runs of fields the callback reads. The test's classes hold
# no others, so a callback that reads one more does not compile; the runs the rule records are its own (cullFields).
CALLBACK_KINDS = {
    'b_gg': ('daB_GG_c', [('field_0x6be', 'mArmL2Rot')]), 'e_bs': ('e_bs_class', [('field_0x6aa', 'field_0x6b2')]),
    'e_bu': ('e_bu_class', [('jaw_rot', 'jaw_rot')]), 'e_cr': ('e_cr_class', [('head_rot', 'head_rot')]),
    'e_dd': ('e_dd_class', [('field_0x6b8', 'field_0x6bc')]),
    'e_dn': ('e_dn_class', [('field_0x6f6', 'field_0x6fa'), ('field_0x762', 'field_0x830')]),
    'e_gi': ('daE_GI_c', [('field_0x67e', 'field_0x67e')]), 'e_hm': ('daE_HM_c', [('field_0x5c0', 'field_0x5d2')]),
    'e_kk': ('daE_KK_c', [('field_0x758', 'field_0x758')]), 'e_kr': ('e_kr_class', [('field_0xe7c', 'field_0xebc')]),
    'e_mf': ('e_mf_class', [('field_0x6d6', 'field_0x6da'), ('field_0x742', 'field_0x812')]),
    'e_oc': ('daE_OC_c', [('field_0x6d0', 'field_0x6d2')]), 'e_ph': ('daE_PH_c', [('mHeadRotX', 'mHeadRotY')]),
    'e_rd': ('e_rd_class', [('aim_type', 'head_angle_y'), ('field_0xa32', 'field_0xa32'), ('field_0xabc', 'field_0xade')]),
    'e_sf': ('e_sf_class', [('mHeadAngleY', 'mHeadBobAngleY')]), 'e_sh': ('e_sh_class', [('field_0x6ac', 'field_0x6ae')]),
    'e_st': ('e_st_class', [('mStFeet', 'mStFeet')]), 'e_tt': ('daE_TT_c', [('mFootJoints', 'mFootJoints')]),
    'e_wb': ('e_wb_class', [('field_0x688', 'field_0x688'), ('field_0x6d8', 'field_0x6de'), ('body_angle', 'leader')]),
    'e_ww': ('daE_WW_c', [('field_0x67c', 'field_0x67e')]), 'e_yr': ('e_yr_class', [('field_0xe84', 'field_0xec4')]),
}


def declared(header, owner, first, last):
    """The fields of a class from `first` to `last`."""
    lines = header[header.index(f'class {owner} '):].splitlines()
    lines = lines[:lines.index('};')]

    def place(field):
        found = [i for i, line in enumerate(lines) if re.search(rf'\b{field}(\[\w+\])*;', line)]
        if len(found) != 1:
            raise SystemExit(f'joints: {field} declared {len(found)} times in {owner}')
        return found[0]
    return '\n'.join(lines[place(first):place(last) + 1]) + '\n'


def callback_kind(name):
    """A reviewed enemy as the test needs it, in a namespace of its own: those fields, and its joint callback."""
    owner, runs = CALLBACK_KINDS[name]
    header, source = read(f'include/d/actor/d_a_{name}.h'), read(f'src/d/actor/d_a_{name}.cpp')
    fields = '    s16 beside{}[4];\n'.join(declared(header, owner, first, last) for first, last in runs)
    for k in range(len(runs) - 1):
        fields = fields.replace('beside{}', f'beside{k}', 1)
    before = ''.join(re.findall(r'^#define PH_JNT_\w+ .*\n', source, re.M) + re.findall(r'^enum Joint \{.*?^\};\n', source, re.M | re.S) +
                     re.findall(r'^struct st_foot \{.*?^\};\n', header, re.M | re.S))
    members, text, call = '', '', 'nodeCallBack'
    if f'int {owner}::ctrlJoint(' in source:
        members, text, call = '    int ctrlJoint(J3DJoint*, J3DModel*);\n', function(source, f'int {owner}::ctrlJoint('), 'JointCallBack'
        if f'int {owner}::JointCallBack(' in source:
            members, text, call = members + '    static int JointCallBack(J3DJoint*, int);\n', text + function(source, f'int {owner}::JointCallBack('), f'{owner}::JointCallBack'
    if '::' not in call:
        text += function(source, f'static int {call}(')
    if name == 'e_rd':  # its leaders' callback, and its rule for the ticks culljoints is off (rdjoints)
        before += ''.join(re.findall(r'^#define ACTOR_SET_NONE .*\n', source, re.M))
        members += ('    mDoExt_McaMorfSO* anm_p = &morf;\n    s8 actor_set = 0;\n' +
                    between(header, '    struct NativeJoints {', '} mNativeJoints;'))
        own = between(source, 'namespace {\n// logic.txt rdjoints', '#endif\n\nstatic int daE_RD_Draw(', False)
        kept = '    static J3DModelData* s_data;\n    static unsigned long long s_visit;\n'  # (each world has a tree of its own)
        if own.count(kept) != 1:
            raise SystemExit('joints: rdVisit in d_a_e_rd.cpp keeps other things')
        text += function(source, 'static int nodeCallBack_B(') + kept.replace('    static', 'static') + own.replace(kept, '')
    for unused in ('        fopAc_ac_c* sp_0x10 = &i_this->actor;\n', '        fopEn_enemy_c* enemy = &i_this->enemy;\n'):
        text = text.replace(unused, '')
    return (f'namespace {name} {{\n{before}struct {owner} : fopAc_ac_c {{\n{fields}    s16 beside[4];\n    FIELDS({runs[0][0]})\n{members}}};\n'
            f'{text}static int callBack(J3DJoint* joint, int when) {{ return {call}(joint, when); }}\n}}\nusing {name}::{owner};\n')


def cut_villagers():
    """What the villagers share in their joint callback, and the part of three classes."""
    header, shared = read('include/d/actor/d_a_npc.h'), read('src/d/actor/d_a_npc.cpp')
    known = function(shared, 'static bool nativeJointFieldsKnown(')
    for path in sorted((SOURCE / 'include/d/actor').glob('d_a_*.h')):
        found = re.search(r'class \w+ : public (?:daNpcT_c|dShopSystem_c)\b', path.read_text())
        source = SOURCE / 'src/d/actor' / f'{path.stem}.cpp'
        if not found or f'fpcNm_{path.stem[4:].upper()}_e:' in known:
            continue
        text = source.read_text()
        # A joint matrix read around J3DModel::getAnmMtx would not be watched.
        if re.search(r'getMtxBuffer|mMtxBuffer|getWeightAnmMtx|getDrawMtx|mpAnmMtx', text):
            raise SystemExit(f'joints: {source.name} reads a joint matrix around getAnmMtx')
        if re.search(r'::ctrlJoint\(', text):
            raise SystemExit(f'joints: {source.name} has a joint callback of its own')
        turns = re.findall(r'^void \w+::afterJntAnm\(int \w+\) \{\n.*?^\}\n', text, re.M | re.S)
        read_there = set(re.findall(r'\b(?:m[A-Z]\w*|field_0x\w+)\b', ''.join(turns))) - {'mDoMtx_stack_c'}
        if not read_there <= {'mStagger', 'mJntAnm', 'mpMorf', 'field_0xdcc', 'field_0xdd0', 'field_0x1004'}:
            raise SystemExit(f'joints: afterJntAnm in {source.name} reads {sorted(read_there)}: are they named in nativeJointFields?')
    after = {name: function(read(f'src/d/actor/d_a_npc_{name}.cpp'), f'void daNpc_{owner}_c::afterJntAnm(')
             for name, owner in (('len', 'Len'), ('ykw', 'ykW'), ('clerkb', 'clerkB'))}
    return {
        'cut_npc_turns.inc': between(header, '    f32 getJntRadX(int param_0) {', '    void clrRad() {', False),
        'cut_npc_fields.inc': declared(header, 'daNpcT_c', 'mCurAngle', 'mAnmFlags') + declared(header, 'daNpcT_c', 'field_0xdcc', 'field_0xdd0'),
        'cut_npc.inc': function(shared, 'static int nativeJointFields(') + known + function(shared, 'void daNpcT_c::setMtx() {') +
                       function(shared, 'int daNpcT_c::ctrlJoint(') + ''.join(after.values()),
    }


def cut_midna():
    """Midna while nothing shows her: her callbacks, her rule, and the places in her tick, her draw and the load of an animation that ask it."""
    header, source, heap = read('include/d/actor/d_a_midna.h'), read('src/d/actor/d_a_midna.cpp'), read('src/d/actor/d_a_player.cpp')
    # A joint matrix read around J3DModel::getAnmMtx would not be watched.
    console = re.sub(r'#if TARGET_PC && !defined\(DUSK_TARGET_3DS\)\n.*?#endif\n', '', source, flags=re.S)
    if re.search(r'getMtxBuffer|mMtxBuffer|getWeightAnmMtx|getDrawMtx|mpAnmMtx', console):
        raise SystemExit('joints: d_a_midna.cpp reads a joint matrix around getAnmMtx')
    # The rule leaves out setBodyPartMatrix: of what that keeps for a later tick, the colours are of the wolf's models, the face of a cutscene.
    parts = function(source, 'void daMidna_c::setBodyPartMatrix() {')
    kept = re.findall(r'^\s*(m[A-Z]\w*|field_0x\w+)[\w.\[\]]* [-+|&]?= ', parts, re.M) + re.findall(r'cLib_\w+\(&(\w+)', parts)
    colours = between(parts, '    if (mpHairhandBmd != NULL) {', '    if (mpModel != NULL) {')
    if set(kept) != {'field_0x6e0', 'field_0x6e8', 'field_0x6ec', 'mNativeFaceCalcPending'} or parts.count('cLib_') != colours.count('cLib_'):
        raise SystemExit(f'joints: setBodyPartMatrix keeps {sorted(set(kept))}: can Midna do without it while nothing shows her?')

    def fields(first, last=None):
        return declared(header, 'daMidna_c', first, last or first)
    return {
        'cut_midna_types.inc': between(source, 'enum Joint {', '\n};\n') + between(header, 'class daMidna_McaMorfCB1_c :', '\n};\n') +
                               between(read('include/d/actor/d_a_player.h'), 'class daPy_anmHeap_c {', '\n};') +
                               function(heap, 'daPy_anmHeap_c::daPy_anmHeap_c(') + function(heap, 'daPy_anmHeap_c::~daPy_anmHeap_c(') + function(heap, 'void daPy_anmHeap_c::initData('),
        'cut_midna_class.inc': between(header, '    enum daMidna_ERFLG0 {', '    enum daMidna_ANM {', False) +
                               between(header, '    void onEndResetStateFlg0(', '    void setFaceNum(', False) +
                               ''.join(between(header, first, '}\n') for first in ('    BOOL checkNoHairScale() const {', '    u32 checkNoDraw() const {', '    bool checkShadowModelDrawSmode() const {')) +
                               fields('field_0x84e') + fields('mFaceBckTimer') + fields('mHairAngleZ', 'mEndResetStateFlg0') + fields('mDemoMode', 'mVoiceFrame') + fields('mHairScale') +
                               between(header, '    bool mNativeUpperIn = false;', '#endif\n', False),
        'cut_midna.inc': function(source, 'int daMidna_McaMorfCB1_c::execute(') +
                         between(source, 'int daMidna_c::modelCallBack(int i_jointNo) {', 'int daMidna_c::initInvModel(', False)
                         .replace('void dNativeJoints_BeforeLoad(J3DModel* model);', '') +
                         ''.join(function(source, f'BOOL daMidna_c::{name}(') for name in ('checkNoDrawState', 'setUpperAnime', 'setFaceAnime')) +
                         'void setCallBacks(J3DModelData* modelData) {\n' + between(source, '        modelData->getJointNodePointer(JNT_WORLD_ROOT)->setCallBack(', '        mpShadowLeftHandShape =', False) + '}\n' +
                         ''.join(function(heap, f'{kind} daPy_anmHeap_c::{name}(') for kind, name in (('JKRHeap*', 'setAnimeHeap'), ('void*', 'loadData'), ('void*', 'loadDataIdx'), ('void*', 'loadDataDemoRID'))),
        'cut_midna_play.inc': between(source, '    mUpperBck.play();\n', '    if (mpModel != NULL && mpFaceBtp != NULL', False),
        'cut_midna_calc.inc': between(source, '    setMatrix();\n#if defined(DUSK_TARGET_3DS)\n    mNativePartsOwed', '    setBodyPartPos();\n'),
        'cut_midna_draw.inc': between(function(source, 'int daMidna_c::draw() {'), '#if defined(DUSK_TARGET_3DS)\n    if (mNativePartsOwed) {', '#endif\n'),
    }


def cut_joints():
    ext, joint, bat = read('src/m_Do/m_Do_ext.cpp'), read('libs/JSystem/src/J3DGraphAnimator/J3DJoint.cpp'), read('src/d/actor/d_a_e_ba.cpp')
    model = read('libs/JSystem/src/J3DGraphAnimator/J3DModel.cpp')
    rule = between(ext, 'bool mDoExt_McaMorfSO::nativeModelCalcPartial(', '// Census: the slots, banned ones first.', False)
    reviewed = {name.lower() for name in re.findall(r'case fpcNm_([BE]_[A-Z0-9]+)_e:', rule)}
    for name in sorted(reviewed):
        text = read(f'src/d/actor/d_a_{name}.cpp')
        # A joint matrix read around J3DModel::getAnmMtx would not be watched.
        if re.search(r'getMtxBuffer|mMtxBuffer|getWeightAnmMtx|getDrawMtx|mpAnmMtx', text):
            raise SystemExit(f'joints: d_a_{name}.cpp reads a joint matrix around getAnmMtx')
        if ('setCallBack(' in text) != (name in CALLBACK_KINDS):
            raise SystemExit(f'joints: d_a_{name}.cpp: are the fields its joint callbacks read known?')
    if not reviewed >= set(CALLBACK_KINDS):
        raise SystemExit(f'joints: the rule no longer names {sorted(set(CALLBACK_KINDS) - reviewed)}')
    return {
        'cut_spans.inc': between(read('include/m_Do/m_Do_ext.h'), 'struct NativeJointSpan {', '\n#endif\n', False),
        'cut_kinds.inc': ''.join(callback_kind(name) for name in CALLBACK_KINDS),
        **cut_villagers(),
        **cut_midna(),
        'cut_joint.inc': '#define DUSK_JOINT_WALK true\n' + between(joint, 'unsigned long long J3DJoint::nativeRequiredJoints(', '#endif\n\nvoid J3DJoint::recursiveCalc() {', False) +
                         function(joint, 'void J3DJoint::recursiveCalc() {'),
        'cut_model.inc': function(model, 'MtxP J3DModel::getAnmMtx(') + function(model, 'bool J3DModel::nativeCalcPartial('),
        'cut_morf.inc': between(ext, '#if defined(DUSK_TARGET_3DS)\n// logic.txt posework (I-LOGIC-41), the quaternions', 'mDoExt_McaMorf::mDoExt_McaMorf(', False) +
                        between(ext, '#if defined(DUSK_TARGET_3DS)\n// As mDoExt_McaMorf::calc.', 'void mDoExt_McaMorfSO::setAnm(', False) +
                        ''.join(function(ext, signature) for signature in (
                            'Quaternion* mDoExt_McaMorfSO::getOldQuaternion() {', 'void mDoExt_McaMorfSO::modelCalc() {', 'void mDoExt_McaMorfSO::getTransform(')),
        'cut_rule.inc': rule,
        'cut_ba.inc': function(bat, 'static void finishKeesePose(') + function(bat, 'static u32 keeseGameplayJoints('),
        'cut_ba_calc.inc': between(bat, '    i_this->mNativePosePartial = J3DModel::sNativeDeferEnvelope', '    MTXCopy(model->getAnmMtx(2)', False)
                           .replace('#endif\n', ''),
    }


WRONG_FIELDS = ('cut_rule.inc', 'moveFields(spans, fields, bytes, true);', '')
MIDNA_FRAME = ('cut_midna.inc', 'nativeJointSpan(upper->mFrame, upper->mFrame)', 'nativeJointSpan(a->mDemoMode, a->mDemoMode)')

def cut_particles():
    """The two files of JParticle with the change, whole, and the two places in the game that use it."""
    # What the steps write is read by a draw and at the birth of a child alone: no callback that runs in a calculation reads it.
    for path in [*(SOURCE / 'src').rglob('*.cpp'), *(SOURCE / 'src').rglob('*.inc')]:
        text = path.read_text(errors='replace')
        for found in re.finditer(r'^\S.*::execute(After)?\(JPABaseEmitter\s*\*.*$', text, re.M):
            body = text[found.start():text.index('\n}', found.start())]
            if re.search(r'mParticleScale|getParticleScale|\bmPrmClr|\bmEnvClr|mPrmColorAlphaAnm|mTexAnmIdx|getWidth|getHeight', body):
                raise SystemExit(f'particles: {found[0]} ({path.name}) uses what an undrawn tick leaves out')
    library = {f'{name}.cpp': (JSYSTEM / f'JParticle/{name}.cpp').read_text().replace('"../../../../platforms', f'"{SOURCE}/platforms')
               for name in ('JPAResource', 'JPAEmitterManager')}
    return {**library,
            'cut_tick.inc': between(read('src/d/d_s_play.cpp'), '    JPAResource::sNativeNoDraw = true;', 'JPAResource::sNativeNoDraw = false;\n'),
            'cut_draw.inc': between(read('src/d/d_particle.cpp'), '        if (mEmitterMng->mNativeOwed != 0) {', '\n        }\n')}


def cut_particledraw():
    """The two files of JParticle that make a group's draws, whole."""
    return {f'{name}.cpp': (JSYSTEM / f'JParticle/{name}.cpp').read_text().replace('"../../../../platforms', f'"{SOURCE}/platforms')
            for name in ('JPAResource', 'JPANative')}


def cut_leaves():
    """The callbacks of the lit particles and their classes, and the files that draw a group."""
    text, header = read('src/d/d_particle.cpp'), read('include/d/d_particle.h')
    calls = ''.join(f'    static JPAParticleCallBack* get{name}PcallBack() {{ static dPa_{kind}light8PcallBack call; return &call; }}\n'
                    for name, kind in (('Light8', ''), ('Gen_b_Light8', 'gen_b_'), ('Gen_d_Light8', 'gen_d_')))
    cuts = cut_particledraw()
    # What the capture holds, for the emulation of GX.
    cuts['JPANative.cpp'] += ('\nnamespace jpanative {\nGXColor testEnv() { return state.env; }\n'
                              'const JUTTexture* testMap() { return state.maps[0]; }\npica::SourcePixel testPixel() { return state.pixel; }\n}\n')
    return {**cuts,
            'cut_classes.inc': between(header, 'class dPa_light8EcallBack : public', 'class dPa_wbPcallBack_c', False) +
            'struct dPa_control_c {\n' + calls + '};\n',
            'cut_leaves.inc': between(text, '#if defined(DUSK_PICA_GAME_DRAW)\n// Native: a leaf is held once', 'static void dPa_group_id_change(', False) +
            between(text, '#if !defined(DUSK_PICA_GAME_DRAW)\nstatic void initiateLighting8(', 'void dPa_modelPcallBack::draw(', False) +
            between(text, 'void dPa_light8PcallBack::execute(', 'void dPa_hermiteEcallBack_c::setOldPosP(', False)}


def cut_searches():
    """The search by name, the layers it relies on, and a look at every judge handed to it."""
    # The names inside a judge that does not write them out itself.
    helpers = {'checkBombActor(': ('include/d/d_bomb.h', 'return fopAcM_GetName(i_actor) == fpcNm_NBOMB_e;', 'fpcNm_NBOMB_e'),
               'IS_VALID_COW_INTERACTION(': ('src/d/actor/d_a_cow.cpp', '#define IS_COW(actor) (fopAcM_GetName((actor)) == fpcNm_COW_e)', 'fpcNm_COW_e')}
    calls = 0
    for path in sorted((SOURCE / 'src/d').rglob('*.cpp')):
        text = path.read_text(errors='replace')
        for judge, names in re.findall(r'fpcM_SearchNamed\(&?(?:\w+::)*(\w+), [^,]+, ([^)]*)\)', text):
            bodies = re.findall(r'^(?:static )?void ?\* ?(?:\w+::)?' + judge + r'\((?:const )?void ?\* ?\w*, void ?\* ?\w*\)\s*\{\n.*?^\}', text, re.M | re.S)
            if len(bodies) != 1:
                raise SystemExit(f'searches: {len(bodies)} judges {judge} in {path.name}')
            tested = set(re.findall(r'\bfpcNm_\w+_e\b', bodies[0]))
            for helper, (header, definition, name) in helpers.items():
                if helper in bodies[0]:
                    if definition not in read(header):
                        raise SystemExit(f'searches: {helper}) is no longer the test of {name}')
                    tested.add(name)
            if names == 'mSrchName' and 'mSrchName == fopAcM_GetName(' in bodies[0]:  # daNpcT_c::srchActor: the name it was told
                tested = {names}
            if tested != set(re.split(r',\s*', names)):
                raise SystemExit(f'searches: {judge} ({path.name}) tests {sorted(tested)}, its search names {names}')
            if re.search(r'\bf(?:op|pc)\w+_(?:delete|\w*[cC]reate)\w*\(', bodies[0]):
                raise SystemExit(f'searches: {judge} ({path.name}) creates or deletes a process')
            calls += 1
        if text.count('fpcM_SearchNamed(') != len(re.findall(r'fpcM_SearchNamed\(&?[\w:]+, [^,]+, [^)]*\)', text)):
            raise SystemExit(f'searches: a call in {path.name} that this check cannot read')
    print(f'searches: the judges of {calls} calls test the names their search gives')
    return {'f_pc_layer.cpp': read('src/f_pc/f_pc_layer.cpp'),
            'cut_search.inc': between(read('src/f_pc/f_pc_executor.cpp'), '// Native New 3DS (logic.txt namesearch): the processes', '#endif\n\nbase_process_class* fpcEx_SearchByID(', False)}


def cut_shadows():
    draw, walk = read('src/d/d_drawlist.cpp'), read('src/d/d_bg_w_kcol.cpp')
    # The walk asks the plane check of the one callback it is ever given.
    if draw.count('.SetCallback(psdRealCallBack)') != 1 or draw.count('.mNativePlaneCheck = psdRealPlaneCheck') != 1:
        raise SystemExit('shadows: the callback and its plane check are not set together')
    return {'d_bg_w_kcol.cpp': walk,
            'cut_walk.inc': function(walk, 'void dBgWKCol::ShdwDraw(').replace('dBgWKCol::ShdwDraw', 'Original::ShdwDraw'),
            'cut_callback.inc': between(draw, 'class ShdwDrawPoly_c : public cBgS_ShdwDraw {', '\n};\n') + function(draw, 'int dDlst_shadowPoly_c::set(const') +
                                function(draw, 'void dDlst_shadowPoly_c::close(') +
                                between(draw, '#if defined(DUSK_TARGET_3DS)\n// What psdRealCallBack asks', '#endif\n') +
                                function(draw, 'static int psdRealCallBack('),
            'cut_clip.inc': between(draw, 'struct NativeShadowPoint {', '\n};\n') + function(draw, 'int nativeShadowClip(') +
                            function(draw, 'bool nativeShadowSeen(') + function(draw, 'f32 nativeShadowSlant(') +
                            function(draw, 'int nativeShadowClipToTile(')}


def cut_spores():
    rain, winds = read('src/d/d_kankyo_rain.cpp'), read('src/d/d_kankyo_wether.cpp')
    return {'cut_types.inc': between(read('include/d/d_kankyo_wether.h'), 'struct HOUSI_EFF {', '\n};') +
                             between(read('include/d/d_kankyo.h'), 'struct WIND_INFLUENCE {', '\n};'),
            'cut_rad2s.inc': function(read('src/SSystem/SComponent/c_math.cpp'), 's16 cM_rad2s(f32 rad) {'),
            'cut_calc.inc': function(rain, 'static void vectle_calc(') + function(rain, 'static void get_vectle_calc(') +
                            function(rain, 'void dKyr_get_vectle_calc(') + function(rain, 'void dKy_set_eyevect_calc2(') +
                            function(read('src/SSystem/SComponent/c_lib.cpp'), 'f32 cLib_addCalc(f32* pvalue'),
            'cut_winds.inc': function(winds, 'static void pntwind_get_info(') + function(winds, 'static void dKyw_pntwind_get_info(') +
                             function(winds, 'cXyz dKyw_pntwind_get_vecpow('),
            'cut_spores.inc': between(rain, '#if defined(DUSK_TARGET_3DS)\n// Native New 3DS: the tick of the spores', '#endif\n\nvoid dKyr_housi_move()', False) +
                              '#endif\n' + function(rain, 'void dKyr_housi_move() {')}


def cut_sporedraw():
    rain, turns = read('src/d/d_kankyo_rain.cpp'), read('src/m_Do/m_Do_mtx.cpp')
    draw = between(rain, '#if defined(DUSK_PICA_GAME_DRAW)\n// The spores as records', '\nvoid dKyr_drawHousi(', False) + function(rain, 'void dKyr_drawHousi(Mtx drawMtx, u8** tex) {')
    # The turn of the camera-facing spores is set by the test.
    draw = draw.replace('    static f32 rot = 0.0f;\n', '')
    return {'cut_types.inc': between(read('include/d/d_kankyo_wether.h'), 'struct HOUSI_EFF {', '\n};'),
            'cut_rad2s.inc': function(read('src/SSystem/SComponent/c_math.cpp'), 's16 cM_rad2s(f32 rad) {'),
            'cut_turn.inc': function(turns, 'void mDoMtx_YrotM(Mtx mtx, s16 y) {'),
            'cut_draw.inc': between(rain, 'struct KyrNativeQuads {', '\n};') + between(rain, 'struct KyrNativeBillboards {', '\n};') +
                            'f32 rot;\n' + draw}


def cut_clouds():
    rain = read('src/d/d_kankyo_rain.cpp')
    draw = between(rain, 'extern "C" void sincosf(', '#endif\nvoid drawVrkumo(', False) + function(rain, 'void drawVrkumo(')
    return {'cut_types.inc': between(read('include/d/d_kankyo_wether.h'), 'struct VRKUMO_EFF {', '\n};'),
            'cut_rad2s.inc': function(read('src/SSystem/SComponent/c_math.cpp'), 's16 cM_rad2s(f32 rad) {'),
            'cut_project.inc': function(read('src/m_Do/m_Do_lib.cpp'), 'void mDoLib_project('),
            # The clock of the clouds' breath is the test's.
            'cut_clouds.inc': 'f32 howa_loop_cnt;\n' + draw.replace('    static f32 howa_loop_cnt = 0.0f;\n', '')}


def cut_blades():
    """The collision mesh, whole, and the fan's own lines that give it a slot and move it."""
    fan = read('src/d/actor/d_a_obj_fan.cpp')
    # Nothing but the fan's Execute, its making and its end may touch the blades.
    if fan.count('field_0x5ac') != 16 or read('include/d/actor/d_a_obj_fan.h').count('field_0x5ac') != 1:
        raise SystemExit('blades: another use of field_0x5ac: does it read the tables of a mesh without a slot?')
    return {'d_bg_w.cpp': read('src/d/d_bg_w.cpp'),
            'cut_fan.inc': between(function(fan, 'int daObjFan_c::Execute('), '    if (field_0xad4 != 0) {\n        if (field_0xacc >',
                                   '    if (field_0xacc > l_max_rotspeed[field_0xad4] * 0.5f)\n    {\n        setCollision();', False)}


def cut_mist():
    """The mist's actor up to its method table, the game's random numbers, and what a point light does to a particle."""
    actor, wind = read('src/d/actor/d_a_kytag12.cpp'), read('src/d/d_kankyo_wether.cpp')
    return {'c_math.cpp': read('src/SSystem/SComponent/c_math.cpp'),
            'cut_actor.inc': between(actor, '#include "d/dolzel_rel.h"', 'static int daKytag12_IsDelete(', False),
            'cut_light.inc': function(wind, 'static void pntwind_get_info(') + function(wind, 'int dKyw_pntlight_collision_list(') +
                             function(wind, 'void dKyw_pntlight_collision_get_info_list(') + function(wind, 'void dKyw_pntlight_collision_get_info(')}


def cut_snow():
    """The snow's actor up to its Create, and the game's random numbers."""
    return {'c_math.cpp': read('src/SSystem/SComponent/c_math.cpp'),
            'cut_actor.inc': between(read('src/d/actor/d_a_kytag13.cpp'), '#include "d/dolzel_rel.h"', 'static int daKytag13_IsDelete(', False)}


def cut_snowdraw():
    """The snow's drawing with what its quads go through. The test starts its turn and the storm's share, and counts the corners' tests."""
    rain = read('src/d/d_kankyo_rain.cpp')
    draw = between(rain, '#if defined(DUSK_PICA_GAME_DRAW)\n// The flakes of dKyr_drawSnow as the records', '\nvoid dKyr_drawSnow(', False) + \
        function(rain, 'void dKyr_drawSnow(Mtx drawMtx, u8** tex) {')
    cull = between(rain, '// Native: a quad whose four corners are all behind the eye', '\n};')
    for line in ('    static f32 rot = 0.0f;\n', '    static f32 S_fubuki_ratio = 0.0f;\n', '\nprivate:\n'):
        assert line in draw
        draw = draw.replace(line, '')
    return {'cut_types.inc': between(read('include/d/d_kankyo_wether.h'), 'struct SNOW_EFF {', '\n};'),
            'cut_calc.inc': function(read('src/SSystem/SComponent/c_lib.cpp'), 'f32 cLib_addCalc(f32* pvalue'),
            'cut_draw.inc': between(rain, '#if defined(DUSK_PICA_GAME_DRAW)\n#define KYR_PICA_ELSE', '#endif\n') +
                            ''.join(between(rain, f'struct KyrNative{name} {{', '\n};') for name in ('Quads', 'WeatherBatch', 'Billboards')) +
                            cull.replace('++quads;', '++quads, ++g_asked;') + 'f32 rot, S_fubuki_ratio;\n' + draw}


def cut_walks():
    """The collision world, whole, with its nine walks renamed, and the same nine as the original has them."""
    world = read('src/d/d_bg_s.cpp')
    now, then = world, []
    for owner, name in (('cBgS', 'LineCross'), ('cBgS', 'GroundCross'), ('cBgS', 'ShdwDraw'), ('dBgS', 'CaptPoly'), ('dBgS', 'WallCorrect'),
                        ('dBgS', 'WallCorrectSort'), ('dBgS', 'RoofChk'), ('dBgS', 'SplGrpChk'), ('dBgS', 'SphChk')):
        found = re.findall(rf'^\w+ {owner}::{name}\([^\n]*\) {{$', world, re.M)
        if len(found) != 1:
            raise SystemExit(f'walks: {len(found)} definitions of {owner}::{name}')
        now = now.replace(found[0], found[0].replace(f'{owner}::', 'Now::'))
        then.append(function(world, found[0]).replace(f'{owner}::{name}(', f'Then::{name}(', 1))
    # Any other walk over the slots would have to be compared too.
    if len(re.findall(r'\bduskBgNext\(', world)) != 7 or len(re.findall(r'\bDUSK_BG_FROM\(', world)) != 16:
        raise SystemExit('walks: another walk by the list: compare it too')
    macros = '#define DUSK_BG_CENSUS(kind)\n' + between(world, '#define DUSK_BG_FIRST_SLOT 0\n', '#endif\n', False)
    return {'d_bg_s.cpp': f'#define DUSK_GAME_DIAGNOSTICS 1\n#include "{TESTS}/repeated_work_walks.hpp"\n' + now.replace('"../../platforms', f'"{SOURCE}/platforms'),
            'd_bg_w.cpp': read('src/d/d_bg_w.cpp'), 'cut_walks.inc': macros + '\n'.join(then)}


def cut_bones():
    """The joint's file, whole, with the switch that keeps the original's walk."""
    return {'J3DJoint.cpp': '#define DUSK_GAME_DIAGNOSTICS 1\n' + read('libs/JSystem/src/J3DGraphAnimator/J3DJoint.cpp')}


def cut_pose():
    """The files of the curves, the joints and the skins, whole, with the switch; the original's sampling of a joint; the morphs."""
    folder, ext = 'libs/JSystem/src/J3DGraphAnimator/', read('src/m_Do/m_Do_ext.cpp')
    files = {f'{name}.cpp': '#define DUSK_GAME_DIAGNOSTICS 1\n' + read(f'{folder}{name}.cpp') for name in ('J3DAnimation', 'J3DJoint', 'J3DMtxBuffer')}
    ways = function(files['J3DAnimation.cpp'], 'void J3DAnmTransformKey::calcTransform(').split('#else\n')
    if len(ways) != 2:
        raise SystemExit('pose: the original\'s sampling of a joint is not where it was')
    files['J3DAnimation.cpp'] += ('void testOriginalTransform(const J3DAnmTransformKey& anm, J3DAnmTransformKeyTable* mAnmTable, f32 frame, u16 jointNo, J3DTransformInfo* pTransform) {\n'
                                  '    f32 *const mScaleData = anm.mScaleData, *const mTransData = anm.mTransData;\n    s16* const mRotData = anm.mRotData;\n    const int mDecShift = anm.mDecShift;\n' +
                                  ways[1].replace('#endif\n', ''))
    return {**files, 'cut_morphs.inc': function(ext, 'static void mDoExt_setJ3DData(') + between(ext, 'mDoExt_morf_c::mDoExt_morf_c() {', 'u32 mDoExt_McaMorf::play(', False) +
            between(ext, 'mDoExt_McaMorfSO::mDoExt_McaMorfSO(', 'int mDoExt_McaMorfSO::play(', False) +
            between(ext, 'mDoExt_McaMorf2::mDoExt_McaMorf2(', 'void mDoExt_McaMorf2::setAnmRate(', False) +
            ''.join(function(ext, signature) for signature in (
                'void mDoExt_McaMorf::getTransform(', 'Quaternion* mDoExt_McaMorfSO::getOldQuaternion() {', 'bool mDoExt_McaMorfSO::nativePose(',
                'void mDoExt_McaMorfSO::nativeKeepPose(', 'void mDoExt_McaMorfSO::getTransform(', 'void mDoExt_McaMorfSO::stopZelAnime(', 'void mDoExt_McaMorf2::stopZelAnime('))}


def cut_values():
    """The model's file, whole and with the parts only the console compiles, with the switch that keeps the former tests and a way in
    to its producer and to the records it writes in place; the scene's lights."""
    model, plain = (read(f'libs/JSystem/src/J3DGraphAnimator/{name}').replace('defined(__3DS__)', '1') for name in ('J3DModel.cpp', 'J3DNativePlain.h'))
    model = model.replace('#include "../../../../platforms/', f'#include "{SOURCE}/platforms/').replace('#include "../J3DGraphBase/', f'#include "{JSYSTEM}/J3DGraphBase/')
    return {'J3DModel.cpp': f'#define DUSK_GAME_DIAGNOSTICS 1\n#include "{SOURCE}/platforms/3ds/native/prefetch.hpp"\n'
                            'namespace dusk::pica::prefetch { void hint(const SourceIdentity&); }\n' + model +
                            'bool testDrawValues(const void* instance, const dusk::pica::UniformBinding& binding, dusk::pica::DrawUniforms& out, void* user) noexcept {\n'
                            '    return nativeGameParameters(instance, binding, out, user);\n}\n'
                            'std::byte* testPlainRecord(const void* instance, const dusk::pica::UniformBinding& slot, const dusk::pica::game::PassView& view,\n'
                            '                           std::byte* at, bool matrices) noexcept {\n    return nativePlainRecord(instance, slot, view, at, matrices);\n}\n',
            'J3DNativePlain.h': plain,
            'cut_lights.inc': function(read('src/d/d_kankyo.cpp'), 'int dKy_nativeGlobalLights(')}


def cut_rooms():
    """The function with the answers it keeps, and all it calls; a part that only the native build compiles is the rule."""
    light, rain = read('src/d/d_kankyo.cpp'), read('src/d/d_kankyo_rain.cpp')
    entry = 'void dKy_setLight_nowroom_actor(dKy_tevstr_c* tevstr_p) {'
    return {'cut_maths.inc': function(read('src/m_Do/m_Do_mtx.cpp'), 'bool mDoMtx_inverseTranspose(') +
                             ''.join(function(rain, signature) for signature in ('static void vectle_calc(', 'static void get_vectle_calc(', 'void dKyr_get_vectle_calc(')),
            'cut_helpers.inc': between(light, 'static u16 lightMaskData[8] = {', '};') + ''.join(function(light, signature) for signature in (
                'void dKy_pos2_get_angle(', 'void dKy_twi_wolflight_set(', 'void dKy_lightdir_set(', 'void dKy_GXInitLightSpot(', 'void dKy_GXInitLightDistAttn(',
                'GXColor dKy_light_influence_col(', 'inline int dLVI_getSWLight(', 'BOOL dKy_lightswitch_check(', 'BOOL dKy_SunMoon_Light_Check(', 'f32 dKy_move_room_ratio(')),
            'cut_rooms.inc': between(light, '#if defined(DUSK_PICA_GAME_DRAW)\n// logic.txt actorlights', entry, False) + function(light, entry)}


def cut_pushes():
    """The checker and what a hit does, whole; its loop once more, for the original's way."""
    checker = read('src/SSystem/SComponent/c_cc_s.cpp')
    return {'c_cc_s.cpp': checker, 'd_cc_s.cpp': read('src/d/d_cc_s.cpp'),
            'cut_original.inc': function(checker, 'void cCcS::ChkCo() {').replace('cCcS::ChkCo', 'Original::ChkCo')}


def cut_chains():
    """The lock's actor, all of it but its method table, and the small functions around it: the frame counter of a big lock's animation among them."""
    actor = read('src/d/actor/d_a_obj_keyhole.cpp')
    frames, actors = read('libs/JSystem/src/J3DGraphAnimator/J3DAnimation.cpp'), read('src/f_op/f_op_actor_mng.cpp')
    return {'cut_scale.inc': function(actor, 'daObj_Keyhole_HIO_c::daObj_Keyhole_HIO_c() {'),
            'cut_actor.inc': between(actor, 'static int nodeCallBack(', 'static DUSK_CONST actor_method_class', False),
            'cut_around.inc': ''.join(function(frames, name) for name in (
                                  'void J3DFrameCtrl::init(s16 endFrame) {', 'int J3DFrameCtrl::checkPass(', 'void J3DFrameCtrl::update() {',
                                  'void J3DFrameCtrl::setAttribute(u8 attr) {')) +
                              ''.join(function(actors, name) for name in (
                                  'f32 fopAcM_searchActorDistanceXZ(', 'void fopAcM_SetMin(', 'void fopAcM_SetMax('))}


def cut_shop():
    """The shop's actor, all of it but its method table, and the memory of its lines."""
    actor, lines = read('src/d/actor/d_a_mg_fshop.cpp'), read('src/m_Do/m_Do_ext.cpp')
    ride = function(actor, 'static void ride_call_back(')
    return {'cut_actor.inc': between(actor, 'enum koro2_parts {', 'static DUSK_CONST actor_method_class', False).replace(ride.rstrip('\n'), ''),
            'cut_ride.inc': ride,
            'cut_lines.inc': function(lines, 'int mDoExt_3Dline_c::init(') + function(lines, 'int mDoExt_3DlineMat0_c::init(')}


def cut_lines():
    """The line materials, all of them, and the drawing core's side. The test sees every colour before it is cut to 8 bits."""
    text, shape = read('src/m_Do/m_Do_ext.cpp'), read('platforms/3ds/native/lines.hpp')
    # What lines.hpp says of a light's falloff.
    assert 'f32 k1 = 0.0f, k2 = 0.0f;' in read('src/d/d_kankyo.cpp') and 'l.distance[0] = 1.0f;' in read('src/d/d_kankyo.cpp')
    text = text.replace(*(f'v.color = {{{", ".join(f"unit({one})" for one in ones)}, 255}};' for ones in (('r', 'g', 'b'), ('seen(r)', 'seen(g)', 'seen(b)'))))
    shape = shape.replace(*(f'{{{", ".join(f"channel({one})" for one in ones)}, 255}}' for ones in (('c.r', 'c.g', 'c.b'), ('seen(c.r)', 'seen(c.g)', 'seen(c.b)'))))
    for name in ('billboards.hpp', 'contracts.hpp', '../../../extern/aurora/include/dolphin/ppc_math.h'):
        shape = shape.replace(f'#include "{name}"', f'#include "{(SOURCE / "platforms/3ds/native" / name).resolve()}"')
    return {'cut_lines.hpp': shape,
            'cut_update.inc': between(text, 'enum InterpKind : u8 {', '};') +
                              between(text, '#if defined(DUSK_PICA_GAME_DRAW)\n// logic.txt lines (I-LOGIC-39)', '#define NATIVE_LINES_CLOCK (void)0\n#endif\n') +
                              ''.join(function(text, name) for name in (
                                  'int mDoExt_3Dline_c::init(', 'int mDoExt_3DlineMat0_c::init(', 'int mDoExt_3DlineMat1_c::init(',
                                  'void mDoExt_3DlineMat0_c::update(int param_0, f32', 'void mDoExt_3DlineMat0_c::update(int param_0, GXColor',
                                  'void mDoExt_3DlineMat1_c::update(int param_0, f32', 'void mDoExt_3DlineMat1_c::update(int param_0, GXColor')),
            'cut_draw.inc': between(text, 'namespace nativeLines {\nnamespace pica = dusk::pica;', '\nvoid mDoExt_nativeLine0(', False) +
                            ''.join(function(text, f'void mDoExt_3Dline{name}') for name in (
                                'Mat0_c::setMaterial() {', 'Mat0_c::draw() {', 'Mat1_c::setMaterial() {', 'Mat1_c::draw() {', 'MatSortPacket::setMat(',
                                'MatSortPacket::draw() {'))}


def cut_hooks():
    """The fish's searches and the question itself, and the two places that put a fish on a hook."""
    fish, rod, said = read('src/d/actor/d_a_mg_fish.cpp'), read('src/d/actor/d_a_mg_rod.cpp'), '\n#if defined(DUSK_TARGET_3DS)\n'
    # Whoever else writes that action to a fish has to say so too.
    for path in [*(SOURCE / 'src').rglob('*.cpp'), *(SOURCE / 'src').rglob('*.inc'), *(SOURCE / 'include').rglob('*.h')]:
        text = path.read_text(errors='replace')
        if 'mg_fish_class' not in text:
            continue
        for found in re.finditer(r'mCurAction\s*(?:=\s*([^=;]*);|[-+*/%&|^]=|\+\+|--)', text):
            value = (found[1] or 'a sum').strip()
            hook = value in ('52', '0x34', 'ACTION_MG_FISH_MF_HIT')
            if not hook and not re.fullmatch(r'\d+|0x[0-9A-Fa-f]+|ACTION_MG_FISH_\w+', value):
                raise SystemExit(f'hooks: {path.name} gives a fish an action this check cannot read: {found[0]}')
            if hook and not re.match(r'\n#if defined\(DUSK_TARGET_3DS\)\n\s*mg_fish_hooked\(\);\n#endif\n', text[found.end():]):
                raise SystemExit(f'hooks: {path.name} puts a fish on a hook and does not say so')
    return {'cut_search.inc': between(fish, 'static void* s_hitfish_sub(', 'static void anm_init(', False),
            'cut_jump.inc': between(fish, 'i_this->mCurAction = ACTION_MG_FISH_MF_HIT;', '#endif\n'),
            'cut_rod.inc': between(rod, 'i_mg_fish->mCurAction = 52;', '#endif\n')}


def cut_doors():
    """The door's question as the 3DS and as the original have it, and the manager: where its lists come and go, and its search."""
    door, manager, data = (read(f'src/d/{name}.cpp') for name in ('actor/d_a_door_shutter', 'd_event_manager', 'd_event_data'))
    changes = ('int dEvent_manager_c::create() {', 'bool dEvent_manager_c::setObjectArchive(', 'void dEvent_manager_c::demoInit() {',
               'void dEvent_manager_c::roomInit(', 'void dEvent_manager_c::roomFinish(', 'void dEvent_manager_c::remove() {')
    # Whatever else gives a list or takes it away has to be counted too (setDbgData is in no build of the game's).
    for path in (SOURCE / 'src').rglob('*.cpp'):
        for found in re.finditer(r'(?:mEventList\[\w+\]|getBase\(\))\.(?:init|set\w+P)\(|getEvt(?:Manager|entManager)\(\)\.mEventList', path.read_text(errors='replace')):
            whole = path.read_text(errors='replace')
            name = re.findall(r'^\w.*\)(?: const)? \{$', whole[:found.start()], re.M)[-1]
            if not name.startswith((*changes, 'void dEvent_manager_c::setDbgData(')):
                raise SystemExit(f'doors: {name} ({path.name}) changes a list of events and does not count it')
    entry = 'void daDoor20_c::makeEventId() {'
    return {'cut_lists.inc': '#include "helpers/string.hpp"\n' + function(data, 'int dEvDtBase_c::init() {') + function(data, 'int dEvDtBase_c::init(char* i_data') +
                             between(manager, 'inline s16 makeCompositId(', '\n}\n') + between(manager, 'static char const DataFileName[]', ';') +
                             'u32 dEvent_listChanges;\n' + ''.join(function(manager, one) for one in changes) +
                             function(manager, 's16 dEvent_manager_c::getEventIdx(fopAc_ac_c* actor, const char* eventName'),
            'cut_door.inc': function(door, entry), 'cut_original.inc': function(door, entry).replace('daDoor20_c::', 'Original::')}


# topic: (what it cuts, planted faults: (fault, file, text, its replacement); each must make the test fail)
TOPICS = {
    'text': (cut_text, [
        ('an entry kept without its id', 'cut_kanji.inc', ' && i_stringID == bmg_inf->entries[found].message_id', ''),
        ('a search that starts after the entry', 'cut_kanji.inc', 'i = found;', 'i = found + 1;'),
    ]),
    'plants': (cut_plants, [
        ('a sway matrix never made', 'cut_sway.inc', 'if (!made) {', 'if (false) {'),
        ('one made mark for every slot', 'cut_sway.inc', 'swayMade[data_p->field_0x02])', 'swayMade[0])'),
        ('a flower with another\'s matrix', 'cut_sway.inc', 'makeSway(var_r29[data_p->field_0x01]', 'makeSway(var_r29[data_p->field_0x01 & 7]'),
        ('a run in another order', 'cut_runs.inc', 'if(first[run])next[last[run]]=at;else first[run]=at;', 'next[at]=first[run];first[run]=at;'),
        ('a fade level drawn with the next', 'cut_runs.inc', '+dNativeLod::foliageRunLevelIndex(blade->mDrawOpacity)', '+(dNativeLod::foliageRunLevelIndex(blade->mDrawOpacity)&~1u)'),
        ('growing grass among the cut', 'cut_runs.inc', 'blade->field_0x02 < -1?growing:', 'blade->field_0x02 < -9?growing:'),
        ('the runs of the room before', 'cut_runs.inc', 'std::memset(first,0,sizeof(first));', ''),
        ('the place among the drawn flowers', 'cut_runs.inc', 'for (auto* f=first;f;f=f->mp_next,++place) {', 'for (auto* f=first;f;f=f->mp_next) {'),
    ]),
    'measure': (cut_measure, [
        ('the measure not in use', 'cut_measure.inc', 'if (byDistance || counted) {', 'if (!byDistance || counted) {'),
        ('the depth without the census', 'cut_measure.inc', 'if (!byDistance || counted) {', 'if (counted) {'),
        ('a census with one measure', 'cut_measure.inc', 'if (byDistance || counted) {', 'if (byDistance) {'),
    ]),
    'joints': (cut_joints, [
        ('the callback\'s fields of the draw, not of the calculation', *WRONG_FIELDS),
        ('the actor left with the recorded fields', 'cut_rule.inc', 'moveFields(spans, fields, fieldsNow, true);', ''),
        *((f'{name}: the fields from {first} not recorded', 'cut_rule.inc', f'take(a->{first}, a->{last});', 'take(a->beside, a->beside);')
          for name, (_, runs) in CALLBACK_KINDS.items() for first, last in runs),
        ('a field of the first Kargarok kind not recorded', 'cut_rule.inc', 'take(a->field_0xe84, a->field_0xec4)', 'take(a->field_0xe84, a->field_0xebe)'),
        ('a field of the second Kargarok kind not recorded', 'cut_rule.inc', 'take(a->field_0xe7c, a->field_0xebc)', 'take(a->field_0xe80, a->field_0xebc)'),
        ('a field of the slug not recorded', 'cut_rule.inc', 'take(a->field_0x5c0, a->field_0x5d2)', 'take(a->field_0x5c0, a->field_0x5cc)'),
        ('no room for the fields taken as none to keep', 'cut_rule.inc', 'if (word == kJointChunks / 32) {\n            dropRecord(r);\n            return false;\n        }', 'if (word == kJointChunks / 32) break;'),
        ('one place for the fields of two records', 'cut_rule.inc', 'l_jointChunksUsed[word] |= 1u << bit;', ''),
        ('room for fields never given back', 'cut_rule.inc', 'l_jointChunksUsed[chunk / 32] &= ~(1u << chunk % 32);', ''),
        ('the callback of another model of the actor', 'cut_rule.inc', 'fields >= 0 && fopAcM_GetMtx(actor) != model->getBaseTRMtx()', 'false'),
        ('a callback nobody reviewed', 'cut_rule.inc', '(slot->callbacks && fields <= 0)', 'false'),
        ('the jaw that the flying skull goes on from left out', 'cut_rule.inc', '1ull << 17 : 0', '0 : 0'),
        ('a joint read late again and again', 'cut_rule.inc', 'setVisit(slot);\n    return true;', 'return true;'),
        *((f'a villager: {first} not recorded', 'cut_npc.inc', f'nativeJointSpan(npc->{first}, npc->{last})', 'nativeJointSpan(npc->beside, npc->beside)')
          for first, last in (('mJntAnm.field_0xe4', 'mJntAnm.field_0xe4'), ('mJntAnm.field_0x148', 'mJntAnm.field_0x148'),
                              ('mStagger.mAngle', 'mStagger.mAngle'), ('mCurAngle', 'mAnmFlags'), ('field_0xdcc', 'field_0xdd0'))),
        ('a villager whose callback reads more', 'cut_npc.inc', 'return false;', 'return true;'),
        ('a Bulblin\'s own rule after a calculation culljoints still owes', 'cut_kinds.inc', 'dNativeJoints_BeforeCalc(morf->getModel());', '{}'),
        ('a Bulblin\'s blend from an old pose when culljoints takes over', 'cut_kinds.inc', 'morf->nativeKeepPose(nj.anm, nj.frame, rdAll(data) & ~rdVisit(data));', ''),
        ('a Bulblin drawn as its own rule left it', 'cut_kinds.inc', 'nj.pending = 1;', ''),
        ('a Bulblin\'s fields of the draw, not of the calculation', 'cut_kinds.inc', 'std::memcpy(inputs, nj.inputs, size);', ''),
        ('the blend a villager\'s callback turns on and off left turned', 'cut_rule.inc', '    mMorfNone = noneNow;\n', ''),
        ('the frame of an animation that a villager set before', 'cut_rule.inc', '    anm->setFrame(frameNow);\n', ''),
        ('a villager whose second animation plays', 'cut_npc.inc', '!(mAnmFlags & ANM_PLAY_BCK) && nativeJointFieldsKnown', 'nativeJointFieldsKnown'),
        ('the scratch matrices of the reader changed', 'cut_rule.inc', 'MTXCopy(stackNow, mDoMtx_stack_c::get());', ''),
        ('skin matrices put off by the reading tick', 'cut_rule.inc', 'J3DModel::sNativeDeferEnvelope = r.deferEnvelope;', ''),
        ('a base matrix of the draw', 'cut_rule.inc', 'model->setBaseTRMtx(r.base);', ''),
        ('a frame of the draw', 'cut_rule.inc', 'r.morf->nativeCalcAs(r.anm, r.frame);', 'r.morf->nativeCalcAs(r.anm, r.morf->nativeFrame());'),
        ('a draw of the joints as they are', 'cut_rule.inc', 'catchUp(model, *r);\n            dNativeLogic::census.jmCatchDraw++;', 'dNativeLogic::census.jmCatchDraw++;'),
        ('a read of a joint left out', 'cut_rule.inc', 'learnRead(model, l_jointSlots[r->slot], bit);\n            catchUp(model, *r);', 'learnRead(model, l_jointSlots[r->slot], bit);'),
        ('what the game wrote to a joint lost', 'cut_rule.inc', 'MTXCopy(kept[j], buffer->getAnmMtx(j));', '{}'),
        ('a blend from an old pose', 'cut_rule.inc', 'r->morf->nativeKeepPose(r->anm, r->frame,', 'if (false) r->morf->nativeKeepPose(r->anm, r->frame,'),
        ('a record given up without its calculation', 'cut_rule.inc', 'catchUp(r.model, r);\n                dNativeLogic::census.cjOld++;', 'dNativeLogic::census.cjOld++;'),
        ('a record given up while its process lives', 'cut_rule.inc', 'r.tick = jointTick();  // asked again 64 ticks later\n                    continue;', 'dropRecord(r);'),
        ('the Keese\'s own calculation not noted in the record', 'cut_rule.inc', 'r->visit |= visit;', ''),
        ('the scale flags of the Keese\'s own calculation lost', 'cut_rule.inc', 'buffer->setScaleFlag(j, flagsKept[j]);', ''),
        ('the Keese\'s skin matrices of the pending calculation', 'cut_rule.inc', 'r->deferEnvelope = true;', ''),
        ('a joint without its parents', 'cut_joint.inc', 'if ((needed & bit) || children)', 'if (needed & bit)'),
        ('Midna: an animation written over before the joints it still owes', 'cut_midna.inc', 'midna->nativeBeforeLoad(this);', '(void)midna;'),
        ('Midna: her animation written over, only the upper one looked at', 'cut_midna.inc', 'i_heap == &mBckHeap[0] || i_heap', 'i_heap'),
        ('Midna: the upper animation written over, only hers looked at', 'cut_midna.inc', ' || i_heap == &mBckHeap[1]', ''),
        ('Midna: a cutscene\'s animation in the place of the upper one', 'cut_midna.inc', 'midna->nativeBeforeLoad(this);', 'if (mArcNo == 0xFFFF) midna->nativeBeforeLoad(this);'),
        ('Midna: the upper animation\'s frame not recorded', *MIDNA_FRAME),
        *((f'Midna: {first} not recorded', 'cut_midna.inc', f'nativeJointSpan(a->{first}, a->{last})', 'nativeJointSpan(a->mEndResetStateFlg0, a->mEndResetStateFlg0)')
          for first, last in (('mBackboneAngleZ', 'mNeckAngle'), ('mStateFlg0', 'mStateFlg0'), ('mDemoMode', 'mDemoMode'), ('mHairScale', 'mHairScale'))),
        ('Midna: the upper animation left in her morph', 'cut_midna.inc', '_this->changeUpperBck();  // a calc in part', '//'),
        ('Midna: her legs moved by the upper animation', 'cut_rule.inc', '1ull << 19 : 0', '0 : 0'),
        ('Midna: a blend from an old pose', 'cut_rule.inc', 'catchUp(model, *r);  // Midna', '//'),
        ('Midna: a blend from the pose of one animation', 'cut_rule.inc', 'if (r->morf->nativeHasCallbacks()) {', 'if (false) {'),
        ('Midna: drawn with her parts where they were', 'cut_midna_draw.inc', 'setBodyPartMatrix();', ''),
        *((f'Midna: her joints left out {when}', 'cut_midna.inc', condition, '') for when, condition in (
            ('while the wolf wears her', 'mpModel == NULL && '), ('in a mode of a cutscene', 'mDemoMode == 0 && '),
            ('while her hair points at an enemy', 'FLG0_UNK_10000000 | '), ('while her face moves by itself', 'FLG0_UNK_800000 | '))),
    ]),
    'joints_verify': (cut_joints, [
        ('the callback\'s fields of the draw, not of the calculation', *WRONG_FIELDS),
        ('a false alarm at what the game writes to a joint left out', 'cut_rule.inc', 'if (checked != NULL) checked->visit |= bit;', ''),
        ('Midna: the upper animation\'s frame not recorded', *MIDNA_FRAME),
        ('Midna: a calculation looked at after one of its animations was written over', 'cut_midna.inc', 'midna->nativeBeforeLoad(this);', '(void)midna;'),
    ]),
    'particles': (cut_particles, [
        ('steps left out of a tick that draws', 'cut_tick.inc', 'JPAResource::sNativeNoDraw = false;', ''),
        ('the steps owed to a draw never made', 'cut_draw.inc', 'mEmitterMng->nativeOwedSteps(param_1);', ''),
        ('a child born of a parent without its steps', 'JPAResource.cpp', '(pCsp == NULL || !ptcl->canCreateChild(work))', 'true'),
        ('a drawn tick counted as one that draws nothing', 'JPAResource.cpp', 'work->mNativeNoSteps = sNativeNoDraw;', 'if (sNativeNoDraw) work->mNativeNoSteps = true;'),
        ('owed steps for a particle not calculated yet', 'JPAResource.cpp', 'if (node->getObject()->mAge >= 0) {\n            calc_p(', 'if (true) {\n            calc_p('),
        ('the children\'s owed steps not made', 'JPAResource.cpp', '            calc_c(work, node->getObject());\n        }\n    }\n}\n\nnamespace {', '        }\n    }\n}\n\nnamespace {'),
        ('an emitter deleted with its steps owed', 'JPAEmitterManager.cpp', 'mNativeOwed--;\n    }\n#endif\n    emtr->setStatus(0x300);',
         '}\n#endif\n    emtr->setStatus(0x300);'),
        ('the fields of an emitter in another order', 'JPAResource.cpp', 'JPAFieldBlock& block = *fields[i];', 'JPAFieldBlock& block = *fields[num - 1 - i];'),
        ('a field added before the one that comes first', 'JPAResource.cpp', ' && !(met & 1 << target)', ''),
        ('a random field at work a tick late', 'JPAResource.cpp', '* (field->every + 1) > field->every', '* (field->every + 1) >= field->every'),
        ('a random number of the next bit', 'JPAResource.cpp', 'x = most * (f32)(s32(emtr->mRndm.get_rndm_u() ^ 0x80000000) >> 9);', 'x = most * (f32)(s32(emtr->mRndm.get_rndm_u() ^ 0x80000000) >> 8) * 0.5f;'),
        ('a field that ends after its last time', 'JPAResource.cpp', 'at < start || at >= end', 'at < start || at > end'),
        ('the random numbers of a deleted particle not drawn', 'JPAResource.cpp', 'ptcl->calc_p(work); // true;', '//'),
        ('a deleted particle kept', 'JPAResource.cpp', 'if (age >= life || (status & 2)) [[unlikely]]', 'if (age >= life) [[unlikely]]'),
        ('a particle that does not follow its emitter', 'JPAResource.cpp', 'status & 0x20 ? &work->mGlobalPos', 'status & 0x10 ? &work->mGlobalPos'),
        ('the height with the rate of the width', 'JPAResource.cpp', 'scaleY = scale.rateY * late', 'scaleY = scale.rateX * late'),
        ('the whole alpha after its last time', 'JPAResource.cpp', '{out, esp->getAlphaDecRate(), whole}', '{out, 0.0f, whole}'),
        ('the other steps left out', 'JPAResource.cpp', 'others[otherNum++] = funcs[i];', ''),
    ]),
    'particledraw': (cut_particledraw, [
        ('the points of a run as large as the first emitter\'s', 'JPAResource.cpp', '                JPASetPointSize(work);\n            } else', '            } else'),
        ('the colours of a run\'s first emitter for all', 'JPAResource.cpp', '                JPARegistPrmEnv(work);\n', ''),
        ('a colour that begins a particle early', 'JPANative.cpp', 'tints[tintCount++] = {used, env};', 'tints[tintCount++] = {used - 4, env};'),
        ('a colour left where a quad was taken out', 'JPANative.cpp', 'tint++->first = kept;', 'tint++;'),
        ('a colour without particles kept', 'JPANative.cpp', '    tinted -= tinted != 0 && tints[tinted - 1].first == count; // nothing came after the last change\n', ''),
        ('every other colour taken for the one before', 'JPANative.cpp', 'if (tints[tintCount - 1].env == env) {', 'if (tints[tintCount - 1].env == env || tintCount == 2) {'),
        ('a colour too many forgotten', 'JPANative.cpp', '    if (tintCount == pica::maxFlatParts) {\n        submit();\n', '    if (tintCount == pica::maxFlatParts) {\n'),
        ('the corners of a part taken for its indices', 'JPANative.cpp', 'own / 4 * 6', 'own'),
        ('the last colour for a record of one', 'JPANative.cpp', 'partCount != 0 ? parts[0].color : pack(state.env)', 'pack(state.env)'),
    ]),
    'leaves': (cut_leaves, [
        ('a leaf without its depth', 'JPANative.cpp', '        sendLeaves(leafLooks[look], true, 0, heldCount);\n', ''),
        ('a faded leaf with a depth', 'JPANative.cpp', 'kind == Leaf::grass && state.prm.a == 255', 'kind == Leaf::grass'),
        ('a feather with a depth', 'JPANative.cpp', 'kind == Leaf::grass && state.prm.a == 255', 'state.prm.a == 255'),
        ('leaves held past another emitter', 'JPAResource.cpp', '    jpanative::beforeEmitter(*emtr);\n#endif\n    work->mpEmtr = emtr;', '#endif\n    work->mpEmtr = emtr;'),
        ('a full pool that loses its leaves', 'JPANative.cpp', '        drawLeaves();\n    }\n    Held& leaf', '        heldCount = leafLookCount = 0;\n    }\n    Held& leaf'),
        ('the leaves of one look for all', 'JPANative.cpp', '&leafLooks[held[first].look] == &look && ', ''),
        ('a record that ends early', 'JPANative.cpp', 'first < end && count < most; first++', 'first < end && count < most; first += 1 + (count == most - 1)'),
        ('the image alone', 'JPANative.cpp', 's.rgbFunction = s.alphaFunction = Combine::modulate;\n        s.rgb = s.alpha', 's.alphaFunction = Combine::modulate;\n        s.rgb = s.alpha'),
        ('the two colours changed', 'JPANative.cpp', 'mix.rgb = {Source::previous, Source::constant, Source::texture0};', 'mix.rgb = {Source::constant, Source::previous, Source::texture0};'),
        ('a quarter of the light', 'JPANative.cpp', '    light.rgbScale = 2;\n', ''),
        ('one breath of wind', 'cut_leaves.inc', '        dPa_setWindPower(param_2);\n        dPa_setWindPower(param_2);\n', '        dPa_setWindPower(param_2);\n'),
        ('a leaf turned the other way', 'cut_leaves.inc', 'f32(-M_PI) / 32768.0f', 'f32(M_PI) / 32768.0f'),
        ('a leaf that hangs from its place', 'cut_leaves.inc', '    middle.y += up.y;\n', '    middle.y -= up.y;\n'),
        ('the light of the emitter before', 'cut_leaves.inc', '    dPa_leafLight.set(color);\n', ''),
        ('the ambient colour of the room for all', 'cut_leaves.inc', 'i_emitter->getUserWork() == 0 ? envLight->actor_amb_col : envLight->bg_amb_col[0]', 'envLight->bg_amb_col[0]'),
        ('a feather lit from its far side', 'cut_leaves.inc', 'if (facing <= 0.0f) {', 'if (facing == 0.0f) {'),
        ('normals of the corners as long as the leaf', 'cut_leaves.inc', '1.0f / (12.5f * 1.4142135f)', '1.0f / 12.5f'),
        ('the alpha reference left as it was', 'JPANative.cpp', '        look.pixel.alphaReference0 = 0;\n', ''),
    ]),
    'searches': (cut_searches, [
        ('a list kept when a process comes or goes', 'cut_search.inc', 'if (l_listedRevision != revision) {', 'if (l_listedNum == 0) {'),
        ('a process that leaves its layer not noticed', 'f_pc_layer.cpp', '++l_searchRevision;\n    l_idIndex.remove(', 'l_idIndex.remove('),
        ('the first name alone', 'cut_search.inc', 'n < i_nameNum; n++) {\n            if (', 'n < 1; n++) {\n            if ('),
        ('a name in the list taken as absent', 'cut_search.inc', 'nameWord(name) |= nameBit(name);', 'nameWord(name) = nameBit(name);'),
        ('a search that goes on after its answer', 'cut_search.inc', 'return (base_process_class*)found;\n                }', '}'),
        ('processes beyond the list passed over', 'cut_search.inc', 'return l_listedNum <= kListed;', 'l_listedNum = l_listedNum < kListed ? l_listedNum : kListed;\n    return true;'),
    ]),
    'shadows': (cut_shadows, [
        ('a plane refused that the callback takes', 'cut_callback.inc', '> -90.f) {\n            return true;', '> -60.f) {\n            return true;'),
        ('the plane of another polygon', 'd_bg_w_kcol.cpp', 'cM3dGPla pla_spF4 = GetTriPla(p_prismList[0]);', 'cM3dGPla pla_spF4 = GetTriPla(p_prismList[1] ? p_prismList[1] : p_prismList[0]);'),
        ('a side that cuts a little left out', 'cut_clip.inc', 'cuts = !(keepBelow ? d <= 0.0f : d >= 0.0f);', 'cuts = !(keepBelow ? d <= 0.01f : d >= -0.01f);'),
        ('the sides in another order', 'cut_clip.inc', 'const int axis = side >> 1;', 'const int axis = 1 - (side >> 1);'),
        ('the points of the side before', 'cut_clip.inc', 'std::swap(points, other);', ''),
        ('a triangle without its last edge', 'cut_clip.inc', 'i + 1 < count ? i + 1 : 0', 'i + 1 < count ? i + 1 : i'),
        ('the hole of a face just short of the light', 'cut_callback.inc', 'if (towards < 0.0f)', 'if (towards < -0.2f)'),
        ('a lift of its own for each triangle', 'cut_callback.inc', '* (-2.0f / std::max(-shdwDrawPoly->getLightVec()->y, 0.5f))', '* (-2.0f * normal->y)'),
        ('a slanting triangle that keeps the place of another', 'cut_callback.inc', 'if (mSlanting == 0) {', 'if (mSlanting != 0) {'),
        ('the slanting triangles left at the end', 'cut_callback.inc', 'std::memmove(getTri() + mCount, getTri() + getTriMax() - mSlanting,', 'std::memmove(getTri() + mCount, getTri() + getTriMax() - mSlanting - 1,'),
        ('a slanting triangle shown whole', 'cut_clip.inc', '? 1.0f : towards / sqrtf(most)', '? 1.0f : 1.0f'),
        ('the backs of the floor drawn', 'cut_clip.inc', '(ax * by - ay * bx) * (eye.z - p[0].z) > 0.0f', 'true'),
        ('the fronts of the floor left out', 'cut_clip.inc', '(eye.z - p[0].z) > 0.0f', '(eye.z - p[0].z) < 0.0f'),
    ]),
    'spores': (cut_spores, [
        ('a point wind not felt', 'cut_spores.inc', 'g_env_light.pntwind[i]->field_0x29 == 0', 'g_env_light.pntwind[i]->field_0x29 == 2'),
        ('a speed left by one forgotten', 'cut_spores.inc', '(speed[0] | speed[1] | speed[2]) != 0', 'speed[0] != 0 && speed[1] != 0'),
        ('a spore put back too late', 'cut_spores.inc', '> 1000000.0f ||', '> 1000400.0f ||'),
        ('the wait after a return not counted', 'cut_spores.inc', 'effect->field_0x3c--;\n        } else if (kyr', ';\n        } else if (kyr'),
        ('no fade under water', 'cut_spores.inc', 'effect->mAlpha *= tick.fade;', ''),
        ('spores still seen after a jump of the camera', 'cut_spores.inc', 'if (tick.jumped) {', 'if (false) {'),
        ('petals moved as spores', 'cut_spores.inc', 'const bool drift = g_env_light.field_0xea9 != 2 && ', 'const bool drift = '),
        ('an angle of the next step', 'cut_rad2s.inc', 'return angle;', 'return angle + 8;'),
    ]),
    'sporedraw': (cut_sporedraw, [
        ('a turn the other way', 'cut_draw.inc', 'b.turn = -cM_ssin(angle) * scale;', 'b.turn = cM_ssin(angle) * scale;'),
        ('a spore on its middle', 'cut_draw.inc', 'b.centre[i] += 0.5f * scale', 'b.centre[i] += 0.0f * scale'),
        ('the wave of the spore before', 'cut_draw.inc', 'phase += 123.0f', 'phase += 122.0f'),
        ('the width with the height\'s breath', 'cut_draw.inc', 'cM_fcos(spore.mScale.y * 6.0f)', 'cM_fcos(spore.mScale.x * 6.0f)'),
        ('left out while a corner shows', 'cut_draw.inc', 'upright ? 20.0f', 'upright ? 9.0f'),
        ('a spore without a place refuses its group', 'cut_draw.inc', '!send() && (!drawable() || !send())', '!send()'),
        ('the group sent as it was after one is left out', 'cut_draw.inc', '        count = kept;\n', ''),
        ('a refused group quad by quad', 'cut_draw.inc', 'n == KyrNativeQuads::storeCorners ||', 'n == 4 ||'),
        ('the quads after a full draw lost', 'cut_draw.inc', 'n == KyrNativeQuads::storeCorners || q + 1 == count', 'n == KyrNativeQuads::storeCorners'),
        ('left out under the edge', 'cut_draw.inc', '1.001f / normal', '0.9f / normal'),
        ('a refused record without its turn', 'cut_draw.inc', 'signs[k][3] * b.turn', 'signs[k][3] * 0.0f'),
        ('one alpha for all', 'cut_draw.inc', 'color.a = spore.mAlpha * opacity;', 'color.a = opacity;'),
    ]),
    'clouds': (cut_clouds, [
        ('a cloud left out at the edge', 'cut_clouds.inc', '- 0.02f :', '+ 0.05f :'),
        ('a wide cloud taken for a narrow one', 'cut_clouds.inc', 'turn - wide <= reach[0]', 'turn - 0.5f * wide <= reach[0]'),
        ('the tilt of the view forgotten', 'cut_clouds.inc', ' - (most > 0.0f ? most : 0.0f);', ';'),
        ('a mirrored cloud judged as itself', 'cut_clouds.inc', 'view.mirrored.holds(away, widest, under, over)', 'view.mirrored.holds(away, widest, over, under)'),
        ('the mirror at the height of the eye', 'cut_clouds.inc', '-2.0f * eye.y / radius', '0.0f'),
        ('the second look at a cloud without its width', 'cut_clouds.inc', '(turn - wide) * (turn - wide)', 'turn * turn'),
        ('a view beside the eye trusted', 'cut_clouds.inc', '< 300.0f', '< 30000.0f'),
        ('the layers\' places exchanged', 'cut_clouds.inc', '{1, 2, 2, 1}', '{2, 1, 1, 2}'),
        ('the clock only of what is drawn', 'cut_clouds.inc', 'phase += steps[turn];\n                if (cloud->alpha <= 0.000001f) {\n                    continue;\n                }',
         'if (cloud->alpha <= 0.000001f) {\n                    continue;\n                }\n                phase += steps[turn];'),
        ('one colour for all layers', 'cut_clouds.inc', 'if (j != 0) {\n                        const f32 shade', 'if (j > 1) {\n                        const f32 shade'),
        ('a cloud too faint for the depth', 'cut_clouds.inc', 'if (pass == 0 && cloud->alpha < 0.45f)', 'if (pass == 0 && cloud->alpha < 0.35f)'),
    ]),
    'blades': (cut_blades, [
        ('tables that never catch up', 'd_bg_w.cpp', '#if defined(DUSK_TARGET_3DS)\n    CatchUpTables();\n#endif', ''),
        ('the tables of the matrix to come', 'd_bg_w.cpp', '    pm_base = &m_mtx;\n', ''),
        ('a slide taken for a turn', 'd_bg_w.cpp', 'pm_vtx_tbl == NULL || !isTurned(*this)', 'pm_vtx_tbl == NULL'),
        ('a counter that waits too', 'd_bg_w.cpp', '    } else {\n        mMoveCounter++;\n    }\n    CopyOldMtx();', '    }\n    CopyOldMtx();'),
        ('the matrix before lost', 'd_bg_w.cpp', '    CopyOldMtx();\n    mTablesBehind = 1;', '    PSMTXCopy(*pm_base, m_mtx);\n    mTablesBehind = 1;'),
        ('planes of the turn before', 'd_bg_w.cpp', '    GlobalVtx();\n    CalcPlane();\n    ClassifyPlane();\n    MakeNodeTree();\n    pm_base = base;',
         '    GlobalVtx();\n    ClassifyPlane();\n    MakeNodeTree();\n    pm_base = base;'),
        ('a mesh in the checks that waits', 'd_bg_w.cpp', 'if (ChkUsed() || dNativeLogic', 'if (dNativeLogic'),
        ('a box the list of the checks never hears of', 'd_bg_w.cpp', '                dBgS_NativeBoxChanged(this);\n', ''),
    ]),
    'walks': (cut_walks, [
        ('a line taken for its start', 'd_bg_s.cpp', 'segment(start.x, end.x)', 'point(start.x)'),
        ('a ground query that looks at its own height', 'd_bg_s.cpp', 'span(pgndchk->GetNowY(), pos.y)', 'point(pos.y)'),
        ('walls without the radius of the circles', 'd_bg_s.cpp', 'span(c.x - cyl.GetR(), c.x + cyl.GetR())', 'point(c.x)'),
        ('walls at the lowest circle alone', 'd_bg_s.cpp', 'span(c.y, c.y + cyl.GetH())', 'point(c.y)'),
        ('a roof query that looks at its own height', 'd_bg_s.cpp', 'span(pos.y, proof->GetNowY())', 'point(pos.y)'),
        ('water at the ground alone', 'd_bg_s.cpp', 'span(pspl->GetHeight(), pspl->GetRoof())', 'point(pspl->GetHeight())'),
        ('a sphere without its radius', 'd_bg_s.cpp', 'span(c.z - r, c.z + r)', 'point(c.z)'),
        ('a box with the depth of its height', 'd_bg_s.cpp', 'span(pbnd->mMin.z, pbnd->mMax.z)', 'span(pbnd->mMin.y, pbnd->mMax.y)'),
        ('a column without its width', 'd_bg_s.cpp', 'span(c.minX, c.maxX), span(c.minZ, c.maxZ), unbounded', 'point(c.minX), span(c.minZ, c.maxZ), unbounded'),
        ('a room taken for an empty box', 'd_bg_s.cpp', 'if (dzb == NULL || dzb->pm_vtx_tbl == NULL) {\n        return {unbounded, unbounded, unbounded};', 'if (dzb == NULL || dzb->pm_vtx_tbl == NULL) {\n        return {};'),
        ('an object registered without its box', 'd_bg_s.cpp', 'l_ChkSlots.add(i, duskBgListBox(l_ChkDzb[i]));', 'l_ChkSlots.add(i, {});'),
        ('a box noted in the slot of a neighbour', 'd_bg_s.cpp', 'l_ChkSlots.set(i_dzb->DuskGetId(), duskBgListBox(i_dzb));', 'l_ChkSlots.set(i_dzb->DuskGetId() ^ 1, duskBgListBox(i_dzb));'),
        ('a box that stays behind its mesh', 'd_bg_w.cpp', '                dBgS_NativeBoxChanged(this);\n', ''),
        ('a wall scan that ends on the last object it met', 'd_bg_s.cpp', 'pacch->SetNowActorInfo(mark.slot, const_cast<void*>(mark.object), mark.actor);', ''),
        ('a mesh without tables asked for its box', 'd_bg_s.cpp', 'if (dzb == NULL || dzb->pm_vtx_tbl == NULL) {\n        return true;', 'if (dzb == NULL) {\n        return true;'),
        ('the first priority\'s walls alone', 'd_bg_s.cpp', 'j = duskBgNext(j + 1, range.end, reach)) {', 'j = i ? 256 : duskBgNext(j + 1, range.end, reach)) {'),
    ]),
    'walks_verify': (cut_walks, [
        ('a line taken for its start', 'd_bg_s.cpp', 'segment(start.x, end.x)', 'point(start.x)'),
        ('a box that stays behind its mesh', 'd_bg_w.cpp', '                dBgS_NativeBoxChanged(this);\n', ''),
        ('the mark of the whole scan on another object', 'd_bg_s.cpp', 'mark.slot = last;', 'mark.slot = last ^ 1;'),
    ]),
    'bones': (cut_bones, [
        ('a younger joint that starts where its elder ended', 'J3DJoint.cpp', 'younger == NULL && callback == NULL', 'callback == NULL'),
        ('a second callback with the children\'s state', 'J3DJoint.cpp', 'callback == NULL && own == NULL', 'own == NULL'),
        ('a calc of its own passed on to the relatives', 'J3DJoint.cpp', 'own == NULL && !outermost', '!outermost'),
        ('a walk that leaves the state of its last joint', 'J3DJoint.cpp', ' && !outermost)', ')'),
        ('the parent\'s scale not put back', 'J3DJoint.cpp', '        J3DSys::mParentS = parentScale;\n', ''),
        ('a minus zero kept', 'J3DJoint.cpp', 'local[i][0] = row[0] = 0 + a2 * b20', 'local[i][0] = row[0] = a2 * b20'),
        ('a sum in another order', 'J3DJoint.cpp', 'a3 + (a2 * b23 + (a0 * b03 + (a1 * b13)))', 'a3 + a2 * b23 + (a0 * b03 + (a1 * b13))'),
        ('the joint\'s copy of the product not stored', 'J3DJoint.cpp', 'local[i][3] = row[3] =', 'row[3] ='),
        ('a joint outside the mask', 'J3DJoint.cpp', 'if (masked && !((visit >> joint->getJntNo()) & 1)) {', 'if (false) {'),
    ]),
    'pose': (cut_pose, [
        ('the segment of the sample before taken without a look', 'J3DAnimation.cpp', 'if (!holds(kx, tick)) kx = findSegment(tracks.count[3], data + tracks.pose[6], tick, still[0]);', ''),
        ('a segment that holds its end', 'J3DAnimation.cpp', 'return unsigned(tick - key[0]) < unsigned(key[3] - key[0]);', 'return unsigned(tick - key[0]) <= unsigned(key[3] - key[0]);'),
        ('one axis by the keys of another', 'J3DAnimation.cpp', 'findSegment(tracks.count[4], data + tracks.pose[7]', 'findSegment(tracks.count[4], data + tracks.pose[6]'),
        ('a curve that goes on past its last key', 'J3DAnimation.cpp', 'if (tick < keys[0] || tick >= keys[last * 3]) {', 'if (tick < keys[0]) {'),
        ('a curve before its first key', 'J3DAnimation.cpp', 'if (tick < keys[0] || tick >= keys[last * 3]) {', 'if (tick >= keys[last * 3]) {'),
        ('a search that ends one segment early', 'J3DAnimation.cpp', 'high > 1;) {\n            const unsigned mid = high >> 1;\n            if (tick', 'high > 2;) {\n            const unsigned mid = high >> 1;\n            if (tick'),
        ('the floor of a negative frame', 'J3DAnimation.cpp', 'if (floor > frame) --floor;', ''),
        ('the floor of another frame', 'J3DAnimation.cpp', '        l_floor = floor;\n', ''),
        ('a frame no key can hold', 'J3DAnimation.cpp', 'if (!(frame > -32768.0f && frame < 32768.0f)) {', 'if (false) {'),
        ('the hint read as a number of keys', 'J3DAnimation.cpp', 'return animated & Short ? count[channel] & MostKeys : count[channel];', 'return count[channel];'),
        ('times that go back taken short', 'J3DAnimation.cpp', 'if (!(keys[stride] >= keys[0])) {', 'if (false) {'),
        ('tangents a float rounds taken short', 'J3DAnimation.cpp', 'wide(keys[2]) || wide(keys[5])', 'false'),
        ('a tangent on each side taken for one', 'J3DAnimation.cpp', 'if (stride != 3 || span', 'if (span'),
        ('times too far apart taken short', 'J3DAnimation.cpp', 'span > 0x7FFF || ', ''),
        ('more keys than the count holds', 'J3DAnimation.cpp', 'if (count > J3DNativeJointTracks::MostKeys) {', 'if (false) {'),
        ('the second tangent without its sign', 'J3DAnimation.cpp', 'length * key[5] - climb - lifting', 'length * key[5] - climb + lifting'),
        ('one arc with the time of another', 'J3DAnimation.cpp', '(frame - z.time) / z.span', '(frame - y.time) / z.span'),
        ('an angle that is not shifted', 'J3DAnimation.cpp', 'nativeTurn(frame, tick, tracks, mRotData, mDecShift,', 'nativeTurn(frame, tick, tracks, mRotData, 0,'),
        ('a scale or a move that holds its end', 'J3DAnimation.cpp', 'if (!(frame >= key[0] && frame < key[stride])) {', 'if (!(frame >= key[0] && frame <= key[stride])) {'),
        ('a move that goes on past its last key', 'J3DAnimation.cpp', 'if (keys[last * stride] <= frame) return keys[last * stride + 1];', ''),
        ('the scales alone', 'J3DAnimation.cpp', 'if (tracks.animated & 0x1c7) nativeScalars(', 'if (tracks.animated & 0x007) nativeScalars('),
        ('a scaled joint made as one of scale one', 'J3DJoint.cpp', 'if (!checkScaleOne(transInfo.mScale) || (', 'if (('),
        ('a scaled parent not seen', 'J3DJoint.cpp', '(joint->getScaleCompensate() == 1 && !checkScaleOne(J3DSys::mParentS))) {\n        return false;', 'false) {\n        return false;'),
        ('the scale of the parent before handed on', 'J3DJoint.cpp', '    J3DSys::mParentS = transInfo.mScale;\n    duskOwnMatrix', '    duskOwnMatrix'),
        ('the flag of a scaled parent', 'J3DJoint.cpp', 'mtxBuf->setScaleFlag(jntNo, checkScaleOne(J3DSys::mCurrentS));', 'mtxBuf->setScaleFlag(jntNo, 1);'),
        ('a turn about the last axis left out', 'J3DJoint.cpp', '(info.mRotation.x | info.mRotation.y | info.mRotation.z) != 0', '(info.mRotation.x | info.mRotation.y) != 0'),
        ('a minus zero kept', 'J3DJoint.cpp', 'kept[0] = now[0] = 0 + a2 * b20', 'kept[0] = now[0] = a2 * b20'),
        ('a sum in another order', 'J3DJoint.cpp', 'kept[3] = now[3] = a3 + (a2 * b23 + (a0 * b03 + (a1 * b13)))', 'kept[3] = now[3] = a3 + a2 * b23 + (a0 * b03 + (a1 * b13))'),
        ('the joint\'s own matrix not stored', 'J3DJoint.cpp', 'kept[2] = now[2] =', 'now[2] ='),
        ('a blend from the quaternion before', 'cut_morphs.inc', '    if (quatMark(info) != QuatMade) {\n        makeOwedQuat(info, quat);\n    }\n#endif\n    JMAQuatLerp', '#endif\n    JMAQuatLerp'),
        ('a quaternion made again in a blend', 'cut_morphs.inc', '#endif\n    quatMark(info) = QuatMade;\n}', '#endif\n}'),
        ('a quaternion owed and not marked', 'cut_morphs.inc', '        quatMark(info) = QuatOwed;\n', ''),
        ('quaternions handed out without those owed', 'cut_morphs.inc', 'for (u16 jnt = 0; jnt < joints; jnt++) {\n            if (quatMark', 'for (u16 jnt = 1; jnt < joints; jnt++) {\n            if (quatMark'),
        ('two animations with an old mark', 'cut_morphs.inc', '                quatMark(var_r30) = QuatMade;\n', ''),
        ('a blend over before its end', 'cut_morphs.inc', '*reinterpret_cast<const u32*>(&ratio) - 0x3F800000', '*reinterpret_cast<const u32*>(&ratio) - 0x3F000000'),
        ('a callback without its joint\'s pose', 'cut_morphs.inc', '        mpCallback1->execute(jnt_no, pose);\n    }\n    keepQuat(pose, &mpQuat[jnt_no]);', '    }\n    keepQuat(pose, &mpQuat[jnt_no]);'),
        ('a callback of the older morph without its joint\'s pose', 'cut_morphs.inc', '        mpCallback1->execute(jntNo, pose);\n    }\n    keepQuat(pose, &mpQuat[jntNo]);', '    }\n    keepQuat(pose, &mpQuat[jntNo]);'),
        ('a model that keeps its joints\' places moved', 'cut_morphs.inc', 'if (mTranslate) {\n        getTransform(jnt_no, pose);', 'if (false) {\n        getTransform(jnt_no, pose);'),
        ('the product of another joint', 'J3DMtxBuffer.cpp', 'nativeSkinProduct(buffer->mpAnmMtx[idx], tree->getInvJointMtx(idx)', 'nativeSkinProduct(buffer->mpAnmMtx[idx], tree->getInvJointMtx(indices[0])'),
        ('the products of the tick before', 'J3DMtxBuffer.cpp', '            if (l_envelopeStamp[idx] != generation) {\n                l_envelopeStamp[idx] = generation;\n                nativeSkinProduct', '            if (l_envelopeStamp[idx] == 0) {\n                l_envelopeStamp[idx] = generation;\n                nativeSkinProduct'),
        ('a skin without an entry', 'J3DMtxBuffer.cpp', 'const int count = mixNum > 1 ? mixNum : 1;', 'const int count = mixNum;'),
        ('the flag of a skin\'s last joint alone', 'J3DMtxBuffer.cpp', '            scale &= scaleFlags[idx];\n            if', '            scale = scaleFlags[idx];\n            if'),
        ('the words of an inverse matrix as they lie', 'J3DMtxBuffer.cpp', 'return std::bit_cast<f32>(be32(words[n]));', 'return std::bit_cast<f32>(words[n]);'),
        ('a skin that starts at a minus zero', 'J3DMtxBuffer.cpp', 'static inline void nativeSkinSum(const BE(u16)* indices, const BE(f32)* weights, int count, f32* out) {\n    f32 m00 = 0.0f', 'static inline void nativeSkinSum(const BE(u16)* indices, const BE(f32)* weights, int count, f32* out) {\n    f32 m00 = -0.0f'),
        ('a switch that does not go back', 'J3DAnimation.cpp', 'if (DUSK_POSE_WORK && (tracks.animated & J3DNativeJointTracks::Short) && nativeTick(frame, tick)) {', 'if ((tracks.animated & J3DNativeJointTracks::Short) && nativeTick(frame, tick)) {'),
        ('a verify mode that keeps the short answer', 'J3DAnimation.cpp', '            *pTransform = former;\n', '            pTransform->mRotation.x++;\n'),
    ]),
    'pose_verify': (cut_pose, [
        ('the segment of the sample before taken without a look', 'J3DAnimation.cpp', 'if (!holds(kx, tick)) kx = findSegment(tracks.count[3], data + tracks.pose[6], tick, still[0]);', ''),
        ('a curve before its first key', 'J3DAnimation.cpp', 'if (tick < keys[0] || tick >= keys[last * 3]) {', 'if (tick >= keys[last * 3]) {'),
        ('a move that goes on past its last key', 'J3DAnimation.cpp', 'if (keys[last * stride] <= frame) return keys[last * stride + 1];', ''),
        ('the scale of the parent before handed on', 'J3DJoint.cpp', '    J3DSys::mParentS = transInfo.mScale;\n    duskOwnMatrix', '    duskOwnMatrix'),
        ('the flag of a scaled parent', 'J3DJoint.cpp', 'mtxBuf->setScaleFlag(jntNo, checkScaleOne(J3DSys::mCurrentS));', 'mtxBuf->setScaleFlag(jntNo, 1);'),
        ('a minus zero kept', 'J3DJoint.cpp', 'kept[0] = now[0] = 0 + a2 * b20', 'kept[0] = now[0] = a2 * b20'),
        ('a quaternion of other angles', 'cut_morphs.inc', '#endif\n    JMAEulerToQuat(info->mRotation.x, info->mRotation.y, info->mRotation.z, quat);\n#if', '#endif\n    JMAEulerToQuat(info->mRotation.x, info->mRotation.z, info->mRotation.y, quat);\n#if'),
        ('the products of the tick before', 'J3DMtxBuffer.cpp', '            if (l_envelopeStamp[idx] != generation) {\n                l_envelopeStamp[idx] = generation;\n                nativeSkinProduct', '            if (l_envelopeStamp[idx] == 0) {\n                l_envelopeStamp[idx] = generation;\n                nativeSkinProduct'),
        ('the flag of a skin\'s last joint alone', 'J3DMtxBuffer.cpp', '            scale &= scaleFlags[idx];\n            if', '            scale = scaleFlags[idx];\n            if'),
    ]),
    'values': (cut_values, [
        ('a falloff past the limit taken', 'J3DModel.cpp', 'largest <= 0x49800000u', 'largest <= 0x49800001u'),
        ('a falloff that is no number taken', 'J3DModel.cpp', 'largest <= 0x49800000u', 'largest - 0x7f800001u < 0x7fffffu | largest <= 0x49800000u'),
        ('a falloff of the console\'s zeros taken', 'J3DModel.cpp', 'largest >= 0x00800000u', 'largest >= 1u'),
        ('the largest of two falloffs alone', 'J3DModel.cpp', 'bits[2] & 0x7fffffffu)', '0u)'),
        ('a colour looked at in half', 'J3DModel.cpp', '!((half[0] | half[1]) & 0xff00ff00u)', '!(half[0] & 0xff00ff00u)'),
        ('a sign that is not seen', 'J3DModel.cpp', '& 0xff00ff00u)) {', '& 0x7f007f00u)) {'),
        ('blue and alpha the wrong way round', 'J3DModel.cpp', '(half[1] | half[1] >> 8) << 16', '(half[1] << 8 | half[1] >> 16) << 16'),
        ('a constant colour that is not copied', 'J3DModel.cpp', '                    std::memcpy(&target, color, 4);\n', ''),
        ('the light of another slot', 'J3DModel.cpp', 'dKy_nativeGlobalLights(held, 1, 1u << i)', 'dKy_nativeGlobalLights(held, 1, 2u << i)'),
        ('the first light of the scene for every slot', 'J3DModel.cpp', 'dKy_nativeGlobalLights(held, 1, 1u << i)', 'dKy_nativeGlobalLights(held, 1, 0xffu)'),
        ('the lights of the colour alone', 'J3DModel.cpp', 'left = rgbLights | alphaLights; left', 'left = rgbLights; left'),
        ('a light that adds to both', 'J3DModel.cpp', 'inAlpha = (alphaLights >> i & 1u) != 0', 'inAlpha = alphaLit'),
        ('the mask of an unlit channel', 'J3DModel.cpp', 'rgbLit ? rgb->getLightMask() : 0u', 'rgb->getLightMask()'),
        ('a colour read as bytes that is signed', 'J3DModel.cpp', 'binding.parameterColors & ~binding.parameterSigned & 127u', 'binding.parameterColors & 127u'),
        ('signed registers by the mask of the bytes', 'J3DModel.cpp', 'for (unsigned i = 0; binding.parameterSigned && i < 3', 'for (unsigned i = 0; binding.parameterColors && i < 3'),
        ('the last indirect stage missed', 'J3DModel.cpp', '16); left; --left) bits', '16); left > 1; --left) bits'),
        ('a warp by the lowest bits alone', 'J3DModel.cpp', 'return (bits & 0x1fffffu) != 0;', 'return (bits & 0x7fu) != 0;'),
        ('a warp beside a baked motion', 'J3DModel.cpp', 'warped = !binding.motionCode && !binding.phaseAtlas &&', 'warped = !binding.phaseAtlas &&'),
        ('a cone without its cosine', 'cut_lights.inc', 'spot != GX_SP_OFF ? std::cos', 'spot > GX_SP_FLAT ? std::cos'),
        ('the lights of the pass before', 'J3DNativePlain.h', '(held.pass ^ pass) | (held.mask ^ mask)', '(held.mask ^ mask)'),
        ('the lights of another mask', 'J3DNativePlain.h', '(held.pass ^ pass) | (held.mask ^ mask)', '(held.pass ^ pass)'),
        ('another light in the last slots', 'J3DNativePlain.h', 'i < 8; i += 4', 'i < 4; i += 4'),
        ('the joints of the pass before', 'J3DNativePlain.h', ' && held.pass == pass ? held.group', ' ? held.group'),
        ('the joints of another model', 'J3DNativePlain.h', 'held.model == model && held.base == base', 'held.base != nullptr'),
        ('a fog by its first numbers', 'J3DNativePlain.h', 'i < 11; ++i', 'i < 10; ++i'),
        ('a model whose colours the CPU makes', 'J3DNativePlain.h', 'model->mVtxColorCalc || ', ''),
        ('movable scenery as any model', 'J3DNativePlain.h', 'if (pica::actorFog.lookup(', 'if (false && pica::actorFog.lookup('),
        ('a missing colour without its default', 'J3DNativePlain.h', 'if (channelDefault.requested && ', 'if (false && '),
        ('a lit alpha', 'J3DNativePlain.h', '(alpha & 2) || ', ''),
        ('a channel of another attenuation', 'J3DNativePlain.h', '(rgb & 0x7c2) != 0x702', '(rgb & 0x1c2) != 0x102'),
        ('a copy with the lights of the material', 'J3DNativePlain.h', 'own ? own->light : ', ''),
        ('a copy with the coordinates of the material', 'J3DNativePlain.h', 'own && own->texMtx[index] ? own->texMtx[index] : ', ''),
        ('a coordinate that stays sent', 'J3DNativePlain.h', 'if (source == unit && still(transform)) continue;', ''),
        ('a coordinate of a mode, after the matrix', 'J3DNativePlain.h', ' || (matrix->getTexMtxInfo().mInfo & 0x3f) : active', ' : active'),
        ('a projection of another space', 'J3DNativePlain.h', 'post ? pica::PositionSource::posed : pica::PositionSource::object', 'pica::PositionSource::posed'),
        ('a projection J3D works out at the draw', 'J3DNativePlain.h', '(mode == 9 && post)', 'mode == 9'),
        ('a register past a byte', 'J3DNativePlain.h', '& 0xff00ff00u) return nullptr;', '& 0xff000000u) return nullptr;'),
        ('a register past its signed range', 'J3DNativePlain.h', 'parameters.registers[c] > 1023', 'parameters.registers[c] > 1024'),
        ('a pattern at rest sent', 'J3DNativePlain.h', 'shown && shown != slot.pattern', 'shown'),
        ('a copy of the depth asked for by both sides', 'J3DNativePlain.h', 'std::uint8_t(form << 4)',
         'std::uint8_t((lit && lit->mCullMode == 0) << 1 | form << 4)'),
        ('a mirrored palette not told', 'J3DNativePlain.h', 'std::uint8_t(form << 4)', 'std::uint8_t((form & 1) << 4)'),
    ]),
    'rooms': (cut_rooms, [
        ('an answer for any view', 'cut_rooms.inc', 'take(j3dSys.getViewMtx(), 12);', ''),
        ('a view without its last number', 'cut_rooms.inc', 'take(j3dSys.getViewMtx(), 12);', 'take(j3dSys.getViewMtx(), 11);'),
        ('an answer for any room\'s lights', 'cut_rooms.inc', 'take(room_lights, room_light_num * 8);', ''),
        ('the last light\'s kind and switch', 'cut_rooms.inc', 'room_light_num * 8);', 'room_light_num * 8 - 1);'),
        ('a room with fewer lights', 'cut_rooms.inc', '0x80 | room_light_num |', '0x80 |'),
        ('a switched light', 'cut_rooms.inc', 'which |= (dKy_lightswitch_check(&room_lights[i], room_no) == TRUE) << (16 + i);', ''),
        ('a sky that comes or goes', 'cut_rooms.inc', ' | sky << 3 |', ' |'),
        ('the sun', 'cut_rooms.inc', 'take(&kankyo->sun_pos, 3);', ''),
        ('the moon', 'cut_rooms.inc', 'take(&kankyo->moon_pos, 3);', ''),
        ('the eye below the moon', 'cut_rooms.inc', 'if ((sky && camera != NULL) || carried) {', 'if (carried) {'),
        ('the eye of a light the camera carries', 'cut_rooms.inc', 'if ((sky && camera != NULL) || carried) {', 'if (sky && camera != NULL) {'),
        ('what the eye looks at', 'cut_rooms.inc', 'take(&camera->view.lookat.center, 3);', ''),
        ('no camera', 'cut_rooms.inc', '(camera != NULL) << 4', '1 << 4'),
        ('the room\'s size for a carried light', 'cut_rooms.inc', 'which |= u32(kankyo->light_size) << 24;', ''),
        ('an effect light that comes or goes', 'cut_rooms.inc', ' | effects << 8;', ';'),
        ('an effect light that moves', 'cut_rooms.inc', 'take(&kankyo->field_0x0c18[__builtin_ctz(left)], 10);', ''),
        ('an effect light\'s kinds', 'cut_rooms.inc', '[__builtin_ctz(left)], 10);', '[__builtin_ctz(left)], 9);'),
        ('the first effect light alone', 'cut_rooms.inc', 'take(&kankyo->field_0x0c18[__builtin_ctz(left)], 10);', 'take(&kankyo->field_0x0c18[__builtin_ctz(effects)], 10);'),
        ('an actor\'s own strength', 'cut_rooms.inc', 'take(&tevstr_p->field_0x374, 1);', ''),
        ('the height for a room\'s models', 'cut_rooms.inc', 'take(&kankyo->field_0x127c, 1);', ''),
        ('an actor\'s answer for a room\'s models', 'cut_rooms.inc', 'const bool high = effects != 0 && tevstr_p->Type >= 16;', 'const bool high = false;'),
        ('a room without its lights', 'cut_rooms.inc', ' || (room_lights == NULL && room_light_num != 0)', ''),
        ('an answer between two rooms', 'cut_rooms.inc', ' || light_ratio != 1.0f', ''),
        ('an answer of the actor\'s own room', 'cut_rooms.inc', '(tevstr_p, room_lights, room_light_num, room_no, light_ratio);',
         '(tevstr_p, dComIfGp_roomControl_getStatusRoomDt(0)->getLightVecInfo(), room_light_num, room_no, light_ratio);'),
        ('a row too short for the longest', 'cut_rooms.inc', '4 * 3 + 6 * 10', '3 * 3 + 6 * 10'),
        ('an answer never kept', 'cut_rooms.inc', '        from(Copy{kept->from});\n', ''),
        ('the place of a light alone', 'cut_rooms.inc', 'own != 0 ? 0x3f : effect', 'own | effect'),
        ('the direction of the sun', 'cut_rooms.inc', 'turned = room | effect', 'turned = own | effect'),
        ('the falloff of the sun', 'cut_rooms.inc', 'shaped = own | effect', 'shaped = room | effect'),
        ('another actor\'s colours', 'cut_rooms.inc', 'coloured = effect;', 'coloured = own | effect;'),
        ('an effect light without its colour', 'cut_rooms.inc', 'coloured = effect;', 'coloured = 0;'),
        ('an unused light left lit', 'cut_rooms.inc', '0x3f & ~(own | effect)', '0'),
        ('the mask of another call', 'cut_rooms.inc', '        lightMask = kept->mask;\n        return true;', '        return true;'),
        ('a verify mode that counts nothing', 'cut_rooms.inc', 'lightMismatches += differ', 'lightMismatches += 0'),
        ('a verify mode that takes the kept answer', 'cut_rooms.inc', '            light = made[i];\n        }\n        dNativeLogic', '        }\n        dNativeLogic'),
        ('a rule that does not turn off', 'cut_rooms.inc', 'DUSK_ACTOR_LIGHTS == dNativeLogic::Off || ', ''),
    ]),
    'rooms_verify': (cut_rooms, [
        ('an answer for any view', 'cut_rooms.inc', 'take(j3dSys.getViewMtx(), 12);', ''),
        ('an actor\'s own strength', 'cut_rooms.inc', 'take(&tevstr_p->field_0x374, 1);', ''),
        ('the place of a light never given', 'cut_rooms.inc', 'own != 0 ? 0x3f : effect', 'effect'),
        ('the direction of the sun', 'cut_rooms.inc', 'turned = room | effect', 'turned = own | effect'),
        ('the direction of a room\'s light never given', 'cut_rooms.inc', 'turned = room | effect', 'turned = effect'),
        ('the falloff of a light never given', 'cut_rooms.inc', 'shaped = own | effect', 'shaped = effect'),
        ('an effect light without its colour', 'cut_rooms.inc', 'coloured = effect;', 'coloured = 0;'),
        ('an unused light left lit', 'cut_rooms.inc', '0x3f & ~(own | effect)', '0'),
        ('the mask of another call', 'cut_rooms.inc', '        kept->mask = lightMask;\n', ''),
    ]),
    'mist': (cut_mist, [
        ('a particle blown away taken for one at rest', 'cut_actor.inc', '(effect_p->mStatus ^ 1) | effect_p->field_0x40', 'effect_p->mStatus ^ 1'),
        ('a smaller reach of the player', 'cut_actor.inc', 'mistBox(i_player, 190.0f, -100.0f, 250.0f,', 'mistBox(i_player, 165.0f, -100.0f, 250.0f,'),
        ('a player reached from above alone', 'cut_actor.inc', 'mistBox(i_player, 190.0f, -100.0f, 250.0f,', 'mistBox(i_player, 190.0f, 0.0f, 250.0f,'),
        ('the reach of a dark mist itself', 'cut_actor.inc', 'mist[i]->field_0xc + 100.0f;\n        mistBox', 'mist[i]->field_0xc;\n        mistBox'),
        ('a light at the height of the particle', 'cut_actor.inc', '100.0f - light->mRadius, 100.0f + light->mRadius', '-light->mRadius, light->mRadius'),
        ('boxes without the sway', 'cut_actor.inc', 'const f32 x = i_side + l_mist.sway.x + i_slide + 1.0f;', 'const f32 x = i_side + 1.0f;'),
        ('boxes without the fall', 'cut_actor.inc', 'i_at.y + i_high + i_fall + 1.0f', 'i_at.y + i_high + 1.0f'),
        ('one box for the heights of all', 'cut_actor.inc', 'all.low = low < all.low ? low : all.low;', ''),
        ('the lights of a wolf', 'cut_actor.inc', 'i < l_kytag.lightCount && !l_kytag.nowWolf', 'i < l_kytag.lightCount && l_kytag.nowWolf'),
        ('a particle too low to stay', 'cut_actor.inc', 'y < i_lowest || size', 'size'),
        ('a particle whose size is held', 'cut_actor.inc', 'size >= 0x460CA000 /* 9000.0f */ || ', ''),
        ('a small particle taken without its growth', 'cut_actor.inc', '            mistGrow(effect_p);\n', ''),
        ('a small particle that _standard counts', 'cut_actor.inc', '            if (!l_mist.grows) {\n                break;\n            }\n', ''),
        ('the step of another particle', 'cut_actor.inc', 'sway.each ? i & 63 : (i >> 4) & 15', 'sway.each ? i & 15 : (i >> 4) & 15'),
        ('the sines the wrong way round', 'cut_actor.inc', 'effect_p[k].mPosition.y = (first[k] + 1.0f)', 'effect_p[k].mPosition.y = (second[k] + 1.0f)'),
        ('another piece of the slope', 'cut_actor.inc', 'y[k] < i_slopes[1].below ? 1 : 2', 'y[k] <= i_slopes[1].below + 1.0f ? 1 : 2'),
        ('a slope without its rise', 'cut_actor.inc', '            y[k] += slope[k]->rise;\n', ''),
        ('the sine of a birth after a run', 'cut_actor.inc', 'l_mist.sine = mistSway(effect_p, i, num);', 'mistSway(effect_p, i, num);'),
        ('particles counted in another column', 'cut_actor.inc', 'l_mist.taken[part] += num;', 'l_mist.taken[part ^ 1] += num;'),
        ('a spell of the first particle ignored', 'cut_actor.inc', 'KY12_MIST_BEGIN(false, temp_r25->mEffect[0].field_0x42 == 0, inMN08);', 'KY12_MIST_BEGIN(false, true, inMN08);'),
        ('a turn of the light sword ignored', 'cut_actor.inc', 'g_env_light.field_0x1054 == 2000 && i_this->field_0x575 != 1 &&', 'g_env_light.field_0x1054 == 2000 ||'),
        ('a player held by the bodies alone', 'cut_actor.inc', '            player->current.pos.z = 2650.0f;\n        }\n#endif', '        }\n#endif'),
        ('a random number too many', 'cut_actor.inc', 'cM_rndFList(falls, i_num, -5.0f, -10.0f);', 'cM_rndFList(falls, kMistRun, -5.0f, -10.0f);'),
        ('a generator with another factor', 'c_math.cpp', '24375042u', '24375041u'),
        ('a state beyond its prime', 'c_math.cpp', ' || b >= 30307', ''),
        ('a verify mode that sees no difference', 'cut_actor.inc', 'std::memcpy(v.effects, effects, size);', ''),
    ]),
    'snow': (cut_snow, [
        ('a new flake taken for one that falls', 'cut_actor.inc', 'u8(i_flake.mStatus - 1) <= 1', 'u8(i_flake.mStatus) <= 2'),
        ('a flake about to start again', 'cut_actor.inc', 'within(floatBits(i_flake.mScale), 0x39800000,', 'within(floatBits(i_flake.mScale), 0x38000000,'),
        ('a second copy about to start again', 'cut_actor.inc', 'within(floatBits(i_flake.field_0x30), 0x39800000,', 'within(floatBits(i_flake.field_0x30), 0x38000000,'),
        ('a first copy 500 from the eye', 'cut_actor.inc', 'floatBits(away)) < 0x48742400', 'floatBits(away)) <= 0x48742400'),
        ('a second copy 500 from the eye', 'cut_actor.inc', 'floatBits(baseAway)) < 0x48742400', 'floatBits(baseAway)) <= 0x48742400'),
        ('both copies at the place of the first', 'cut_actor.inc', 'baseX = l_snow.eye.x - io_flake.mBasePos.x', 'baseX = l_snow.eye.x - io_flake.mPosition.x'),
        ('the ground of the eye away from it', 'cut_actor.inc', '? l_snow.nearRest : l_snow.rest', '? l_snow.rest : l_snow.nearRest'),
        ('a flake a little above the ground taken for a high one', 'cut_actor.inc', ' + 32.0f;', ' + 1.0f;'),
        ('a height that holds for the first copy alone', 'cut_actor.inc', ' || u32(ordered(e.mBasePos.y)) - u32(low) > u32(span)', ''),
        ('a fall of any size', 'cut_actor.inc', '> 0x41C00000 /* 24.0f */', '> 0x7F800000'),
        ('the wave of a first copy that lies', 'cut_actor.inc', 'snowFly(io_flake.mBasePos, i_wind, i_speed, i_fall, 3.0f, *i_last);', 'snowFly(io_flake.mBasePos, i_wind, i_speed, i_fall, 3.0f, i_wave);'),
        ('a wave that ends with its run', 'cut_actor.inc', '    io_wave.set(last->x, last->y, last->z);\n', ''),
        ('the wave of a high flake forgotten', 'cut_actor.inc', '        last = &wave;\n', ''),
        ('a second copy that sways as far as the first', 'cut_actor.inc', 'snowFly(e.mBasePos, wind, speed, fall, 3.0f, wave);', 'snowFly(e.mBasePos, wind, speed, fall, 3.7f, wave);'),
        ('a flake that comes down where it is', 'cut_actor.inc', '    if (io_height != i_rest) {\n', '    {\n'),
        ('a fade without its largest step', 'cut_actor.inc', 'if (step > 0.05f) {', 'if (false) {'),
        ('a fade without its smallest step', 'cut_actor.inc', 'if (step < 0.0001f) {', 'if (false) {'),
        ('a flake in the air that keeps its size', 'cut_actor.inc', '        io_scale = 0.5f;\n        return;', '        return;'),
        ('a speed beyond its target', 'cut_actor.inc', '                speed[k] = target[k];\n', ''),
        ('a speed without its smallest step', 'cut_actor.inc', 'size < 0x3C23D70A /* 0.01f */', 'size < 0'),
        ('a speed without its largest step', 'cut_actor.inc', 'size > 0x3DCCCCCD /* 0.1f */', 'false'),
        ('a first angle without its limits', 'cut_actor.inc', '!within(floatBits(stepX[k]), 0x3B000000, 0x44800000) || ', ''),
        ('a second angle without its limits', 'cut_actor.inc', ' || !within(floatBits(stepZ[k]), 0x3B000000, 0x44800000)', ''),
        ('a cosine in the place of a sine', 'cut_actor.inc', 'const f32 wave = sineX[0], turn = sineX[1];', 'const f32 wave = sineX[1], turn = sineX[0];'),
        ('half of a turn', 'cut_actor.inc', '& 0xFFF8', '& 0x7FF8'),
        ('the corner of room 5', 'cut_actor.inc', 't.hides = room == 5;', 't.hides = false;'),
        ('the wind of room 0 a flake late', 'cut_actor.inc', 'l_snow.turn + 1 : i_last', 'l_snow.turn : i_last'),
        ('the ground of room 3', 'cut_actor.inc', 'room == 0 || room == 3 ? -22.0f', 'room == 0 ? -22.0f'),
        ('the ground of room 6', 'cut_actor.inc', 'room == 6 ? 950.0f : ', ''),
        ('the ground of room 9', 'cut_actor.inc', 'room == 9 ? -50.0f : ', ''),
        ('the ground of room 13', 'cut_actor.inc', 'room == 13 ? 0.0f :', ''),
        ('numbers for flakes that are not there', 'cut_actor.inc', 'cM_rndFours(run.numbers, num,', 'cM_rndFours(run.numbers, kSnowRun,'),
        ('a number too early', 'c_math.cpp', 'rndSumAfter<2>(a2, b2, c2)', 'rndSumAfter<1>(a2, b2, c2)'),
        ('a step rounded down', 'c_math.cpp', '((u64(power) << 32) + prime - 1) / prime', '(u64(power) << 32) / prime'),
        ('a state beyond its prime', 'c_math.cpp', ' || b >= 30307', ''),
        ('a verify mode that keeps nothing to compare', 'cut_actor.inc', '    std::memcpy(v.left, (const void*)flake_p, sizeof(v.left));\n', ''),
        ('a verify mode that moves a flake twice', 'cut_actor.inc', '    std::memcpy((void*)flake_p, before, sizeof(before));\n', ''),
        ('a verify mode that draws twice', 'cut_actor.inc', '    cM_initRnd(rnd[0], rnd[1], rnd[2]);\n', ''),
        ('a check without the random numbers', 'cut_actor.inc', ' || std::memcmp(v.rnd, rnd, sizeof(rnd)) != 0', ''),
        ('a check without the wave', 'cut_actor.inc', 'std::memcmp(&v.wave, &i_wave, sizeof(cXyz)) != 0', 'false'),
    ]),
    'snowdraw': (cut_snowdraw, [
        ('a flake wider than its bounds', 'cut_draw.inc', 'kWidest = 18.01f', 'kWidest = 14.0f'),
        ('a lean left out of the depth', 'cut_draw.inc', ' + fabsf(cull.axisY[1]) * askew + 0.01f', ' + 0.01f'),
        ('a lean left out of the height', 'cut_draw.inc', ' * kWidest + fabsf(cull.axisY[0]) * askew;', ' * kWidest;'),
        ('a lean left out of what shows for sure', 'cut_draw.inc', 'inside = fabsf(cull.axisY[0]) * askew * 0.5f + deep;', 'inside = deep;'),
        ('the depth left out of what shows for sure', 'cut_draw.inc', ' * askew * 0.5f + deep;', ' * askew * 0.5f;'),
        ('a quad half behind the eye left out', 'cut_draw.inc', 'behind = deep;', 'behind = 0.0f;'),
        ('a quad at the edge without its depth', 'cut_draw.inc', 'outside = high + 1.03f * deep + 0.1f;', 'outside = high;'),
        ('a quad at the edge without its height', 'cut_draw.inc', 'outside = high + 1.03f * deep + 0.1f;', 'outside = 1.03f * deep + 0.1f;'),
        ('an edge without the slack of one in a hundred', 'cut_draw.inc', 'fabsf(y) - 1.0101f * w', 'fabsf(y) - w'),
        ('a height without its sign', 'cut_draw.inc', 'bitsOf(fabsf(y) - 1.0101f * w)', 'bitsOf(y - 1.0101f * w)'),
        ('a size whole too near the eye', 'cut_draw.inc', ' * 1.000001f;', ' * 0.9999f;'),
        ('a size whole where the root still rounds below', 'cut_draw.inc', ' * 1.000001f;', ';'),
        ('a size that never shrinks', 'cut_draw.inc', 'return (close > 1.0f ? 1.0f : close) * size;', 'return size;'),
        ('the usual size at any scale', 'cut_draw.inc', 'return bitsOf(scale) == bitsOf(kUsual) ? kind.usual :', 'return true ? kind.usual :'),
        ('the usual colour at any scale', 'cut_draw.inc', 'return bitsOf(scale) == bitsOf(kUsual) ? kind.color[k] :', 'return true ? kind.color[k] :'),
        ('flakes of a storm no larger', 'cut_draw.inc', 'g_env_light.field_0xe92 == 0 ? 10.0f : 14.0f', '10.0f'),
        ('a share of the wind left out', 'cut_draw.inc', 'k == 1 ? ratio * (220.0f', 'k == 1 ? (220.0f'),
        ('a second copy in the colour of the first', 'cut_draw.inc', 'put(q, size2, color(kind, 1, e.field_0x30));', 'put(q, size2, color(kind, 0, e.field_0x30));'),
        ('a second copy as large as the first', 'cut_draw.inc', 'sizeAt(kind, e.field_0x30)', 'sizeAt(kind, e.mScale)'),
        ('a reflection by the scale of its own copy', 'cut_draw.inc', 'color(kind, 2, e.field_0x30) :', 'color(kind, 2, e.mScale) :'),
        ('a reflection in the colour of its copy', 'cut_draw.inc', 'color(kind, second == mirror ? 2 : 1, e.field_0x30)', 'color(kind, 1, e.field_0x30)'),
        ('every scale trusted', 'cut_draw.inc', 'return (bitsOf(e.mScale) | bitsOf(e.field_0x30)) >= 0x40000000;', 'return false;'),
        ('the scale of one copy trusted', 'cut_draw.inc', '(bitsOf(e.mScale) | bitsOf(e.field_0x30)) >=', 'bitsOf(e.mScale) >='),
        ('a flake of an odd scale asked by its first quads alone', 'cut_draw.inc', 'second == none ? 5 : 15', '5'),
        ('a floor without an end', 'cut_draw.inc', 'if (second == mirror && stay == 0) {', 'if (false) {'),
        ('a floor that ends a hair too far', 'cut_draw.inc', '(p.z < 3000.0f ? 15 : 13)', '(p.z <= 3000.0f ? 15 : 13)'),
        ('a floor that ends a hair too far for the second copy', 'cut_draw.inc', '(q.z < 3000.0f ? 15 : 7)', '(q.z <= 3000.0f ? 15 : 7)'),
        ('the floor of room 0 where no snow blows', 'cut_draw.inc', 'stay == 0 ? g_env_light.field_0xe90 != 0 :', 'stay == 0 ||'),
        ('the floor of room 6', 'cut_draw.inc', 'stay == 6 ? 952.0f', 'stay == 6 ? 950.0f'),
        ('the floor of room 9', 'cut_draw.inc', 'stay == 9 ? -52.0f', 'stay == 9 ? -50.0f'),
        ('a room whose floor does not mirror', 'cut_draw.inc', ' || stay == 13)', ')'),
        ('the second quad of a storm in another place', 'cut_draw.inc', '.lift * 50.0f', '.lift * 49.0f'),
        ('falling snow in the ruins', 'cut_draw.inc', 'if (passed) {', 'if (false) {'),
        ('the flakes room 4 hides', 'cut_draw.inc', '!(stay == 4 && ', '!(false && '),
        ('a storm over a floor that mirrors', 'cut_draw.inc', '!(mirrors && twice) && ', ''),
        ('a view without numbers', 'cut_draw.inc', 'bitsOf(inside) < kEnd && bitsOf(outside) < kEnd', 'true'),
        ('an angle of no camera', 'cut_draw.inc', 'zoom > 0.0f && bitsOf(whole) < kEnd', 'true'),
        ('flakes that are not there', 'cut_draw.inc', 'if (e->mStatus == 0) {', 'if (false) {'),
        ('a flake lost between two draws', 'cut_draw.inc', 'io_flake = i;', 'io_flake = i + 1;'),
        ('a store that runs over', 'cut_draw.inc', 'out + room - kMost;', 'out + room - 1;'),
        ('a second copy before the reflection of the first', 'cut_draw.inc', '        if (second != none && (live & 2)) {\n', '        if (live & 4) {\n            put(q, size2, color(kind, 1, e.field_0x30));\n        }\n        live &= ~4u;\n        if (second != none && (live & 2)) {\n'),
        ('a corner test of the second copy by the size of the first', 'cut_draw.inc', 'n < 2 ? size : size2', 'size'),
        ('a corner test of a reflection at its copy', 'cut_draw.inc', 'n == 1 ? p2 :', 'n == 1 ? p :'),
        ('quads at the edge drawn without a test', 'cut_draw.inc', 'for (left &= live; left != 0;', 'for (left = 0; left != 0;'),
        ('a lean by another number', 'cut_draw.inc', 'const f32 skew = (i / 500.0f) * lean;', 'const f32 skew = ((i + 1) / 500.0f) * lean;'),
        ('a verify mode without a way to see', 'cut_draw.inc', 'n * sizeof(own[0])) != 0', '0) != 0'),
        ('a verify mode that counts no records', 'cut_draw.inc', 'n != flakes.boards.count - before ||', 'false ||'),
        ('a verify mode whose loop starts a new store', 'cut_draw.inc', 'if (on && KyrNativeBillboards::capacity - flakes.boards.count <= kMost) {', 'if (false) {'),
    ]),
    'pushes': (cut_pushes, [
        ('a box no wider than its shape', 'c_cc_s.cpp', '    radius += 1.0f;\n', ''),
        ('a box no higher than its shape', 'c_cc_s.cpp', '(s32)(bottom - 1.0f);\n    o_box.y1 = (s32)(top + 1.0f);', '(s32)bottom;\n    o_box.y1 = (s32)top;'),
        ('a cylinder turned inside out', 'c_cc_s.cpp', 'fabsf(s.cyl->GetR())', 's.cyl->GetR()'),
        ('boxes for sizes that round too much', 'c_cc_s.cpp', 'kFar = 262144.0f', 'kFar = 268435456.0f'),
        ('a box for a place that is no number', 'c_cc_s.cpp', '!(fabsf(at->x) < kFar && fabsf(at->z) < kFar &&', '!(!(fabsf(at->x) >= kFar) && !(fabsf(at->z) >= kFar) &&'),
        ('another shape passed over', 'c_cc_s.cpp', 'o_box = kCoAnywhere;\n    if (s.kind == kCoCyl)', 'o_box = {};\n    if (s.kind == kCoCyl)'),
        ('old boxes after a push', 'c_cc_s.cpp', '                        noteShape(pco1_obj - mpObjCo);\n                        noteShape(pco2_obj - mpObjCo);\n', ''),
        ('an old box for the first of the pair', 'c_cc_s.cpp', '                        noteShape(pco1_obj - mpObjCo);\n', ''),
        ('an old box for the second of the pair', 'c_cc_s.cpp', '                        noteShape(pco2_obj - mpObjCo);\n', ''),
        ('old boxes after a callback', 'c_cc_s.cpp', 'if (sNativeHitCallback) {', 'if (false) {'),
        ('the first of the pair forgotten after a callback', 'c_cc_s.cpp', 'for (int i = pco1_obj - mpObjCo;', 'for (int i = pco2_obj - mpObjCo;'),
        ('the first one\'s callback not told', 'd_cc_s.cpp', 'sNativeHitCallback = true;\n#endif\n            cb(co1Obj', '\n#endif\n            cb(co1Obj'),
        ('the second one\'s callback not told', 'd_cc_s.cpp', 'sNativeHitCallback = true;\n#endif\n            cb(co2Obj', '\n#endif\n            cb(co2Obj'),
        ('a search that starts one later', 'c_cc_s.cpp', 'pco2_obj = mpObjCo + coNextTouching(pco2_obj - mpObjCo,', 'pco2_obj = mpObjCo + coNextTouching(pco2_obj - mpObjCo + 1,'),
        ('depths held against widths', 'c_cc_s.cpp', '(box->z1 - i_box.z0)', '(box->z1 - i_box.x0)'),
        ('a search that passes nothing over', 'c_cc_s.cpp', 'for (const CoBox* box = &l_coBox[i];; box++) {', 'for (const CoBox* box = &l_coBox[i];; box++) {\n        return i;'),
        ('boxes made for the pre-check alone', 'c_cc_s.cpp', 'if (preMode != dNativeLogic::Off || boxMode != dNativeLogic::Off) {', 'if (preMode != dNativeLogic::Off) {'),
        ('a verify mode that trusts the boxes', 'c_cc_s.cpp', 'if (boxMode == dNativeLogic::On) {', 'if (boxMode != dNativeLogic::Off) {'),
        ('a verify mode that counts nothing', 'c_cc_s.cpp', 'dNativeLogic::census.ccBoxMismatches++;', ''),
    ]),
    'chains': (cut_chains, [
        ('a lock that moves unseen', 'cut_actor.inc', 'i_this->field_0x2ca8, i_this->field_0x2ae8, actor', 'cXyz(0.0f, 0.0f, 0.0f), i_this->field_0x2ae8, actor'),
        ('a door that moves unseen', 'cut_actor.inc', 'given = {actor->home.pos,', 'given = {cXyz(0.0f, 0.0f, 0.0f),'),
        ('a door that turns unseen', 'cut_actor.inc', 'i_this->field_0x2ae8, actor->current.angle.y}', 'i_this->field_0x2ae8, 0}'),
        ('a floor that rises unseen', 'cut_actor.inc', 'i_this->field_0x2ae8, actor->current.angle.y}', '0.0f, actor->current.angle.y}'),
        ('marks kept after a change', 'cut_actor.inc', '        i_this->mChainsAtRest = 0;\n', ''),
        ('a change never noted', 'cut_actor.inc', '        i_this->mChainsGiven = given;\n', ''),
        ('chains that fall taken for ones at rest', 'cut_actor.inc', 'if (i_this->field_0x2ca6 != 0 || dNativeLogic', 'if (dNativeLogic'),
        ('a hit chain taken for one at rest', 'cut_actor.inc', '            rest &= ~(1 << i);\n', ''),
        ('a sway that ends too soon', 'cut_actor.inc', 'if (i_this->chain_s[i].field_0x238 * 0.2f != 0.0f) {', 'if (i_this->chain_s[i].field_0x238 > 0.001f) {'),
        ('a mark from a tick that swayed', 'cut_actor.inc', '!moved && !swayed', '!moved'),
        ('a mark from a tick that moved', 'cut_actor.inc', '!moved && !swayed', '!swayed'),
        ('a mark never taken back', 'cut_actor.inc', '            i_this->mChainsAtRest &= ~(1 << i);\n', ''),
        ('the mark of another chain', 'cut_actor.inc', 'i_this->mChainsAtRest |= 1 << i;', 'i_this->mChainsAtRest |= 1 << (i ^ 1);'),
        ('a chain held to its first links alone', 'cut_actor.inc', 'std::memcmp(places, links.field_0x58, sizeof(places))', 'std::memcmp(places, links.field_0x58, sizeof(places) / 4)'),
        ('the shared matrix left as the lock leaves it', 'cut_actor.inc', 'if (i == 5) {', 'if (false) {'),
        ('the shared matrix of another link', 'cut_actor.inc', 'model[i_this->chain_num - 1]->getBaseTRMtx()', 'model[i_this->chain_num - 2]->getBaseTRMtx()'),
        ('a rule that does not switch off', 'cut_actor.inc', ' || dNativeLogic::config().chainRest == dNativeLogic::Off ||', ' ||'),
        ('a verify mode that leaves chains alone', 'cut_actor.inc', 'skip = verify ? 0 : rest;', 'skip = rest;'),
        ('a verify mode blind to the angles', 'cut_actor.inc', 'if (moved || std::memcmp(angles, links.field_0x1d8, sizeof(angles)) != 0) {', 'if (moved) {'),
        ('a verify mode blind to the places', 'cut_actor.inc', 'if (moved || std::memcmp(angles', 'if (std::memcmp(angles'),
        ('a verify mode blind to the matrices', 'cut_actor.inc', 'std::memcmp(chain->model[j]->getBaseTRMtx(), *calc_mtx, sizeof(Mtx)) != 0', 'false'),
    ]),
    'shop': (cut_shop, [
        ('a roll that the lures do not feel', 'cut_actor.inc', 'i_this->mLuresHang && !roll;', 'i_this->mLuresHang;'),
        ('lures that hang on the tick of a roll', 'cut_actor.inc', 'bool hang = !roll;', 'bool hang = true;'),
        ('the last lure forgotten', 'cut_actor.inc', 'i < 48 && hang && !rests', 'i < 47 && hang && !rests'),
        ('a lure asked for one of its two sways', 'cut_actor.inc', 'field_0x38 == 0.0f && i_this->mLure[i].field_0x3c == 0.0f;', 'field_0x38 == 0.0f;'),
        ('lures that hang for good', 'cut_actor.inc', 'i_this->mLuresHang = hang;', 'i_this->mLuresHang |= hang;'),
        ('an angle that stands still', 'cut_actor.inc', '        ANGLE_ADD(lure.field_0x36, 4000);\n', ''),
        ('rods that nobody places', 'cut_actor.inc', 'shop_place(i_this, i_this->mRodsStand,', 'shop_place(i_this, true,'),
        ('a board that rests a tick too soon', 'cut_actor.inc', 'i_this->mBoardTicks == 2 &&', 'i_this->mBoardTicks >= 1 &&'),
        ('the models of another board taken for its own', 'cut_actor.inc', ' && (given.hidden || shown == i_this);', ';'),
        ('the last board in view not noted', 'cut_actor.inc', '        shown = given.hidden ? shown : i_this;\n', ''),
        ('a board that moves unseen', 'cut_actor.inc', 'given = {i_this->field_0x4014,', 'given = {cXyz(0.0f, 0.0f, 0.0f),'),
        ('a board that grows unseen', 'cut_actor.inc', 'i_this->actor.scale.x, i_this->field_0x4020,', '1.0f, i_this->field_0x4020,'),
        ('a board that tilts unseen', 'cut_actor.inc', 'i_this->actor.scale.x, i_this->field_0x4020,', 'i_this->actor.scale.x, csXyz(0, 0, 0),'),
        ('a board hidden unseen', 'cut_actor.inc', 'i_this->field_0x400d != 0};', '0};'),
        ('ticks counted on after a change', 'cut_actor.inc', '        i_this->mBoardTicks = 0;\n', ''),
        ('a change never noted', 'cut_actor.inc', '        i_this->mBoardGiven = given;\n', ''),
        ('a frame without its move flag', 'cut_actor.inc', '    i_this->koro2WakuBgw->OnMoveFlag();\n', ''),
        ('parts without their move flag', 'cut_actor.inc', '        i_this->mKoro2[i].bgw->OnMoveFlag();\n', ''),
        ('the matrix stack as the board before leaves it', 'cut_actor.inc', '    MTXCopy(i_this->mBoardStack, mDoMtx_stack_c::get());\n', ''),
        ('a rule that does not switch off', 'cut_actor.inc', 'i_rests && mode != dNativeLogic::Off;', 'i_rests;'),
        ('a verify mode that leaves things alone', 'cut_actor.inc', 'if (rests && mode == dNativeLogic::On) {', 'if (rests) {'),
        ('a verify mode that sees no difference', 'cut_actor.inc', 'i_sum(i_this) != before;', 'false;'),
        ('a verify mode blind to the hooks', 'cut_actor.inc', 'i < 2 && lure.field_0x24 != 3; i++', 'i < 0; i++'),
        ('a verify mode blind to the lines of the rods', 'cut_actor.inc', 'line_mat.getPos(0), 8 * sizeof(cXyz)', 'line_mat.getPos(0), 0'),
        ('a verify mode blind to the meshes', 'cut_actor.inc', 'shop_sum(i_sum, i_bgw->m_inv_mtx, sizeof(Mtx))', 'i_sum'),
        ('a verify mode blind to the ball\'s places', 'cut_actor.inc', 'shop_sum(sum, &BallEndPos, sizeof(BallEndPos))', 'sum'),
        ('a verify mode blind to the places of the parts', 'cut_actor.inc', 'shop_sum(sum, &part.world_pos, sizeof(part.world_pos))', 'sum'),
        ('a link that hangs down taken for one that stands', 'cut_actor.inc', '(rest | row[0] |', '(row[0] |'),
        ('a link that leans far taken for an upright one', 'cut_actor.inc', ' | column[1]) < 1024', ') < 1024'),
        ('a link that leans back taken for one that leans forth', 'cut_actor.inc', '((arcs[row[n]] ^ behind) - behind)', 'arcs[row[n]]'),
        ('a link that leans left taken for one that leans right', 'cut_actor.inc', '(arcs[column[n]] ^ left) - left', 'arcs[column[n]]'),
        ('the root of the square alone', 'cut_actor.inc', 'dusk_frsqrte_f32_fast(flat[n]) * flat[n];', 'sqrtf(flat[n]);'),
        ('a sway from the tick before', 'cut_actor.inc', 'turnX[n] = (u32)(weed.field_0xbc - 5000) << 16;', 'turnX[n] = (u32)(weed.field_0xbc - 5200) << 16;'),
        ('a matrix that turns the other way about', 'cut_actor.inc', 'y[n] += -turnA.first * turnB.second * length[n];', 'y[n] += -turnA.first * length[n];'),
        ('the shared matrix of another weed', 'cut_actor.inc', 'o_angles[0] = a[1];', 'o_angles[0] = a[0];'),
        ('the shared matrix left as it was', 'cut_actor.inc', '        MTXCopy(last, *calc_mtx);\n', ''),
        ('a line that ends a point too soon', 'cut_actor.inc', 'for (int k = 0; k < 15; k++) {\n                line', 'for (int k = 0; k < 14; k++) {\n                line'),
        ('fish that must come nearer', 'cut_actor.inc', 'l_weed_reach = 26.0f', 'l_weed_reach = 24.0f'),
        ('fish that must swim over the ground of the weeds', 'cut_actor.inc', 'x < x1 + l_weed_reach', 'x < x1'),
        ('fish that all touch the same weed', 'cut_actor.inc', 's_fish_sub(i_near[i].fish, i_weed) != NULL) {\n            break;', 's_fish_sub(i_near[i].fish, i_weed) != NULL) {'),
        ('the fish of the first clump at the second', 'cut_actor.inc', 'if (i % 30 == 0) {', 'if (i == 0) {'),
        ('a crowd of fish cut short', 'cut_actor.inc', 'if (!fishList.full && dNativeLogic', 'if (dNativeLogic'),
        ('weeds that do not switch off', 'cut_actor.inc', 'dNativeLogic::config().weeds != dNativeLogic::Off) {', 'true) {'),
        ('weeds in verify mode by the new way', 'cut_actor.inc', '                std::memcpy(&weeds[n], &old[n], sizeof(old[n]));\n', ''),
        ('a verify mode blind to the weeds', 'cut_actor.inc', 'std::memcmp(&weeds[n], &old[n], sizeof(old[n])) != 0', 'false'),
        ('a verify mode blind to the shared matrix', 'cut_actor.inc', 'std::memcmp(last, *calc_mtx, sizeof(last)) != 0', 'false'),
    ]),
    'lines': (cut_lines, [
        ('a rule that does not switch off', 'cut_update.inc', 'mode == dNativeLogic::Off || !dusk', '!dusk'),
        ('a material too large for a record', 'cut_update.inc', ' || !dusk::pica::linestrips::fits(lines, points, mInterpKind == LINE_PER_POINT_WIDTH)', ''),
        ('the eye of the picture before', 'cut_update.inc', '    mNativeEye = dComIfGd_getView()->lookat.eye;\n', ''),
        ('an actor that does not fade', 'cut_update.inc', 'mNativeScale = scale;', 'mNativeScale = 1.0f;'),
        ('a verify mode that makes no strips', 'cut_update.inc', 'return mode == dNativeLogic::On;', 'return true;'),
        ('a material drawn as the rule stands at its draw', 'cut_draw.inc', 'if (mNativeForm == Strips) {', 'if (dNativeLogic::config().lines == dNativeLogic::Off) {'),
        ('a line that does not taper', 'cut_draw.inc', 'f.taper = f.sized ? 0 : mInterpTaper;', 'f.taper = 0;'),
        ('a width of 8 taken for a narrow one', 'cut_draw.inc', '!(f.width < 8.0f)', 'f.width > 8.0f'),
        ('the texture of a wide line as on a narrow one', 'cut_draw.inc', 'f.run = {0.02f, 8.0f / f.width};', ''),
        ('an image without its extent', 'cut_draw.inc', 'f.uvScale = {uvScale[0], uvScale[1]};', 'f.uvScale = {1.0f, 1.0f};'),
        ('sizes never sent', 'cut_draw.inc', 'if (sizes != 0) {', 'if (false) {'),
        ('the first line in the place of all', 'cut_draw.inc', 'i++, line++, out', 'i++, out'),
        ('the number of lights of the picture before', 'cut_draw.inc', '    frame.lightCount = u8(lightCount);\n', ''),
        ('the lights of the picture before', 'cut_draw.inc', 'std::memcpy(static_cast<void*>(&frame.lights[i]), &lights[i], sizeof(pica::LineLight));', ''),
        ('the view of the picture before', 'cut_draw.inc', '    std::memcpy(static_cast<void*>(&frame.view), view, sizeof(frame.view));\n', ''),
        ('the ambient light of the material before', 'cut_draw.inc', '    f.ambient = {ambient[0], ambient[1], ambient[2]};\n', ''),
        ('strips in the place of a refused record', 'cut_draw.inc', '            ++stats.refusedDraw;\n        }\n        return true;', '            ++stats.refusedDraw;\n            return false;\n        }\n        return true;'),
        ('a refused record that is not counted', 'cut_draw.inc', '        } else {\n            ++stats.refusedDraw;\n        }\n        return true;', '        }\n        return true;'),
        ('a verify mode that sees no difference', 'cut_draw.inc', 'std::memcmp(&old, &check.vertices[check.indices[check.next]], sizeof(old)) == 0', 'true'),
        ('a verify mode that sees the last draw alone', 'cut_draw.inc', 'check.same = check.same && ', 'check.same = '),
        ('a verify mode that draws the points', 'cut_draw.inc', '    if (mNativeForm == Points) {', '    if (true) {'),
        ('the end of a line that tapers left open', 'cut_lines.hpp', 'const bool closed = !Sized && f.taper != 0;', 'const bool closed = false;'),
        ('normals in finer steps', 'cut_lines.hpp', 'const float nx = float(whole(cx * 64.0f)) * (1.0f / 64.0f)', 'const float nx = cx'),
        ('a side for a segment that has none', 'cut_lines.hpp', 'if (square < 1e-10f && squareMag(cx, cy, cz) < 8e-11f) {', 'if (square == 0.0f) {'),
        ('the short sum at the limit too', 'cut_lines.hpp', 'square < 1e-10f && squareMag(cx, cy, cz) < 8e-11f', 'square < 8e-11f'),
        ('the root of the square itself', 'cut_lines.hpp', 'const float one = inverseRoot(square);', 'const float one = 1.0f / root(square);'),
        ('half the way found another way', 'cut_lines.hpp', 'out->a[0] = ((x + sx) + (x + cx)) * 0.5f', 'out->a[0] = x + (sx + cx) * 0.5f'),
        ('a line that narrows at its first point', 'cut_lines.hpp', '!first && w.left - 1 < f.taper', 'w.left - 1 < f.taper'),
        ('a line that narrows a point too soon', 'cut_lines.hpp', 'w.left - 1 < f.taper', 'w.left - 1 <= f.taper'),
        ('one size for all the points', 'cut_lines.hpp', '*w.size++ * f.scale', '*w.size * f.scale'),
        ('a texture that starts again on each line', 'cut_lines.hpp', '        along = walk.along;\n', ''),
        ('a texture that runs by the short sum', 'cut_lines.hpp', 'root(squareMag(dx, dy, dz))', 'root(dx * dx + dy * dy + dz * dz)'),
        ('the sign of the quick sum trusted', 'cut_lines.hpp', 'bits(-1.2e-6f * (size + 3.0f * 0x1p20f))', 'bits(-0.0f)'),
        ('light from behind', 'cut_lines.hpp', 'float given = above(share);', 'float given = share;'),
        ('a light in the vertex itself', 'cut_lines.hpp', 'square == 0.0f ? 1.0f : square', 'square'),
        ('a cone that takes light away', 'cut_lines.hpp', 'given *= above(angle);', 'given *= angle;'),
        ('a cone behind the light', 'cut_lines.hpp', 'above(x * toX + y * toY + z * toZ)', '(x * toX + y * toY + z * toZ)'),
        ('a falloff without its square', 'cut_lines.hpp', ' + k2 * oneSquare', ''),
        ('a cone and a falloff in two steps', 'cut_lines.hpp', 'given *= (Cone ? above(angle) : 1.0f) / fall;', 'given = given * (Cone ? above(angle) : 1.0f) / fall;'),
        ('the last light first', 'cut_lines.hpp', 'light(lamps[l], side, corner, count);', 'light(lamps[f.lightCount - 1 - l], side, corner, count);'),
        ('a colour that wraps', 'cut_lines.hpp', 'all > 255 ? 255 : all', 'all'),
        ('places too small for the renderer', 'cut_lines.hpp', 'v->position = {settle(c.x), settle(c.y), settle(c.z)};', 'v->position = {c.x, c.y, c.z};'),
        ('what the renderer had in a vertex', 'cut_lines.hpp', '                v->boneRows = {};\n', ''),
        ('the triangles the other way about', 'cut_lines.hpp', 'index[1] = std::uint16_t(base + k + 1), index[2] = std::uint16_t(base + k + 2);', 'index[2] = std::uint16_t(base + k + 1), index[1] = std::uint16_t(base + k + 2);'),
    ]),
    'hooks': (cut_hooks, [
        ('a fish on a hook since the tick before', 'cut_search.inc', '            l_fishSearch.hooked |= ((mg_fish_class*)a)->mCurAction == ACTION_MG_FISH_MF_HIT;\n', ''),
        ('the last fish of the list alone', 'cut_search.inc', 'l_fishSearch.hooked |= (', 'l_fishSearch.hooked = ('),
        ('a fish that jumps onto a hook unsaid', 'cut_jump.inc', 'mg_fish_hooked();', ''),
        ('a fish the rod hooks unsaid', 'cut_rod.inc', 'mg_fish_hooked();', ''),
        ('the note of a tick kept for the next', 'cut_search.inc', '        l_fishSearch.hooked = false;\n', ''),
        ('the note taken before the list is made', 'cut_search.inc', 'mode != dNativeLogic::Off && fishSearchReady() && !l_fishSearch.hooked', 'mode != dNativeLogic::Off && !l_fishSearch.hooked && fishSearchReady()'),
        ('a list too short for all the fish', 'cut_search.inc', '    return l_fishSearch.usable;\n', '    return true;\n'),
        ('a fish that asks while it is made', 'cut_search.inc', 'fishSearchReady() && !l_fishSearch.hooked', '(fishSearchReady() || true) && !l_fishSearch.hooked'),
        ('a rule that does not switch off', 'cut_search.inc', 'mode != dNativeLogic::Off && fishSearchReady()', 'fishSearchReady()'),
        ('a verify mode that asks nobody', 'cut_search.inc', 'if (none && mode == dNativeLogic::On) {', 'if (none) {'),
        ('a verify mode that sees no difference', 'cut_search.inc', 'census.fishMismatches += fish != NULL;', ''),
    ]),
    'doors': (cut_doors, [
        *((f'{name}: a change not counted', 'cut_lists.inc', f'dEvent_manager_c::{name}{rest} {{\n#if defined(DUSK_TARGET_3DS)\n    dEvent_listChanges++;\n#endif', f'dEvent_manager_c::{name}{rest} {{')
          for name, rest in (('create', '()'), ('setObjectArchive', '(DUSK_CONST char* arcname)'), ('demoInit', '()'), ('roomInit', '(int roomNo)'),
                             ('roomFinish', '(int roomNo)'), ('remove', '()'))),
        ('ids kept through a change of the lists', 'cut_door.inc', ' &&\n                      mEventIds.lists == asked.lists', ''),
        ('the ids of another room', 'cut_door.inc', ' && mEventIds.room == asked.room', ''),
        ('the ids of another kind of door', 'cut_door.inc', ' && mEventIds.kind == asked.kind', ''),
        ('the ids of the other form of Link', 'cut_door.inc', ' && mEventIds.wolf == asked.wolf', ''),
        ('the ids of a door that never asked', 'cut_door.inc', 'mEventIds.made && ', ''),
        ('an ordered event left in the ids', 'cut_door.inc', '        std::memcpy(field_0x692, mEventIds.id, sizeof(field_0x692));\n        std::memset', '        std::memset'),
        ('the number of an ordered event left', 'cut_door.inc', '        std::memset(field_0x6b8, 0xff, sizeof(field_0x6b8));\n', ''),
        ('what the ids came from never noted', 'cut_door.inc', '    mEventIds = asked;\n', ''),
        ('the ids never noted', 'cut_door.inc', '    std::memcpy(mEventIds.id, field_0x692, sizeof(field_0x692));\n', ''),
        ('a rule that does not switch off', 'cut_door.inc', 'if (same && mode == dNativeLogic::On) {', 'if (same && mode != dNativeLogic::Verify) {'),
        ('a verify mode that asks nobody', 'cut_door.inc', 'if (same && mode == dNativeLogic::On) {', 'if (same && mode != dNativeLogic::Off) {'),
        ('a verify mode that sees no difference', 'cut_door.inc', 'std::memcmp(field_0x692, mEventIds.id, sizeof(field_0x692)) != 0', 'false'),
        ('a verify mode that sees half of the ids', 'cut_door.inc', 'std::memcmp(field_0x692, mEventIds.id, sizeof(field_0x692)) != 0', 'std::memcmp(field_0x692, mEventIds.id, 19) != 0'),
    ]),
}

# Random worlds of a run without --runs; those of the joints play 120 pictures for each of 30 kinds of actor.
RUNS = {topic: 20 if topic.startswith('joints') else 60 if topic in ('particledraw', 'leaves') else 100 if topic == 'shop' else 200 for topic in TOPICS}


def clang(topic, *arguments):
    result = subprocess.run([shutil.which('clang++') or 'clang++', *map(str, arguments)],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=120)
    if result.returncode:
        raise SystemExit(f'{topic}: the test does not compile:\n' + result.stdout[-3000:])


def library(topic, cuts, folder, extra):
    """The objects of a topic with a library: the unchanged sources once for each set of flags, the cut ones and the test once for each text they have."""
    kept = folder.parent / f'library{len(extra)}'
    if not kept.exists():
        kept.mkdir()
        for source in LIBRARIES[topic]:
            language = GAME_CXX_FLAGS if source.suffix == '.cpp' else ['-x', 'c', '-std=c11', *GAME_FLAGS]
            clang(topic, *language, *extra, '-c', source, '-o', kept / f'{source.stem}.o')
    included = [text for name, text in sorted(cuts.items()) if not name.endswith('.cpp')]

    def made(source, *flags):
        words = '\0'.join([source.name, cuts.get(source.name, ''), *included])
        out = folder.parent / f'{hashlib.sha256(words.encode()).hexdigest()}-{len(extra)}.o'
        if not out.exists():
            clang(topic, *flags, *GAME_CXX_FLAGS, *extra, '-c', source, '-o', out)
        return out
    return [made(TESTS / f'repeated_work_{topic}_test.cpp', '-I', TESTS, '-I', folder), *sorted(kept.glob('*.o')),
            *(made(folder / name) for name in sorted(cuts) if name.endswith('.cpp')),
            '-Wl,-undefined,dynamic_lookup' if sys.platform == 'darwin' else '-Wl,--unresolved-symbols=ignore-all']


def build(topic, cuts, folder, extra):
    folder.mkdir()
    for name, text in cuts.items():
        (folder / name).write_text(text)
    out = folder / 'test'
    clang(topic, *extra, *(library(topic, cuts, folder, extra) if topic in LIBRARIES else
                           [*FLAGS, '-I', folder, TESTS / f'repeated_work_{topic}_test.cpp']), '-o', out)
    return out


def run(test, runs):
    return subprocess.run([str(test), str(runs)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=300)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('topics', nargs='*', help=f'default: all of {", ".join(TOPICS)}')
    parser.add_argument('--part', default='1/1', metavar='K/N', help='every Nth topic from the Kth: the suite runs the parts side by side')
    parser.add_argument('--runs', type=int, help='default: 200, 20 for the joints')
    parser.add_argument('--no-mutants', action='store_true')
    args = parser.parse_args()
    part, parts = map(int, args.part.split('/'))
    if not 1 <= part <= parts:
        parser.error('--part: from 1/N to N/N')
    caught = 0
    with tempfile.TemporaryDirectory(prefix='dusk-repeated-work-') as tmp:
        for topic in (args.topics or list(TOPICS))[part - 1::parts]:
            cut, mutants = TOPICS[topic]
            cuts, folder, runs = cut(), Path(tmp) / topic, args.runs or RUNS[topic]
            folder.mkdir()
            # The original's library turns angles beyond the range of 16 bits into angles (JPACalcAlphaFlickAnm).
            sanitizers = 'address' if topic in LIBRARIES else 'address,undefined'
            result = run(build(topic, cuts, folder / 'real', ['-O1', '-g', f'-fsanitize={sanitizers}', '-fno-sanitize-recover=all']), runs)
            print(result.stdout[-3000:], end='')
            if result.returncode:
                raise SystemExit(1)
            for index, (fault, name, old, new) in enumerate([] if args.no_mutants else mutants):
                if old not in cuts[name]:
                    raise SystemExit(f'{topic}: planted fault {fault!r}: its text is gone from {name}')
                faulty = {**cuts, name: cuts[name].replace(old, new)}
                if run(build(topic, faulty, folder / str(index), ['-O1']), runs).returncode == 0:
                    raise SystemExit(f'{topic}: planted fault not caught: {fault}')
                caught += 1
    print(f'repeated work: {caught} planted faults caught')


if __name__ == '__main__':
    main()
