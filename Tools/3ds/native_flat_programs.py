#!/usr/bin/env python3
"""Offline native programs of the fixed 2D looks (J2D fills, J2DPicture's
direct draw, the resource fonts), written for the native 2D path.

The game sets these looks with the same TEV formulas every time; only the
colours change (J2DPicture's blend, black and white colours, a font's black
and white). Each formula is lowered here once, on the Mac, by the converter's
material compiler (j3d_native_materials.compile_material) with the colour
registers and konst colours kept as draw parameters, and written into
Source/platforms/3ds/native/flat_programs.inc. At run time the 2D code picks
its program by shape and supplies the colours (flat_programs.hpp); no source
combiner is planned on the console.

Every program is checked against the GX TEV reference
(test_native_tev_lowering.gx_eval) for random colours, texels and raster
colours, both on exact fractions and with every stage rounded to bytes.

  native_flat_programs.py --write     regenerate the .inc
  native_flat_programs.py --check     fail when the .inc differs (tests)"""
from pathlib import Path
import argparse,copy,random,sys
from fractions import Fraction as F
sys.path.insert(0,str(Path(__file__).resolve().parent))
from j3d_native_materials import compile_material,Unsupported
from test_native_tev_lowering import template,gx_eval,native_eval,wire

ROOT=Path(__file__).resolve().parents[2]
OUTPUT=ROOT/'Source/platforms/3ds/native/flat_programs.inc'
OP=(0,0,0,1,0)   # add, no bias, scale 1, clamp, into PREV
NO_MAP=255       # GX_TEXMAP_NULL / GX_TEXCOORD_NULL
COLOR0A0=4       # GX_COLOR0A0
NO_CHANNEL=255   # GX_COLOR_NULL

def stage(rgb,alpha,slot=NO_MAP,raster=NO_CHANNEL,ks=12,ka=28):
    return {'rgb':rgb,'rgb_op':OP,'alpha':alpha,'alpha_op':OP,'coordinate':slot,'texture_slot':slot,'raster':raster,
            'raster_swap':(0,1,2,3),'texture_swap':(0,1,2,3),'konst_color_selector':ks,'konst_alpha_selector':ka}

# The looks, stage by stage as the game sets them (GX colour/alpha argument
# codes). J2DNative.cpp builds the same programs for the source path.
def fill():
    """J2DGrafContext fills: GX_PASSCLR of the vertex colour."""
    return [stage((15,15,15,10),(7,7,7,5),raster=COLOR0A0)]

def font(ramp):
    """JUTResFont::setGX: MODULATE, or lerp(C0, C1, texel) then x vertex colour."""
    if not ramp:return [stage((15,8,10,15),(7,4,5,7),slot=0,raster=COLOR0A0)]
    return [stage((2,4,8,15),(1,2,4,7),slot=0),stage((15,0,10,15),(7,0,5,7),raster=COLOR0A0)]

def picture(count,transparent,ramp,color):
    """J2DPicture::setTevMode: texture 0 (its alpha, or A2 = 255 for an opaque
    image), each further texture blended in by konst K0 (colour, per texture
    K0_A, K0_B, K0_G) and K2 (alpha, K2_A, K2_B, K2_G); then lerp(C0, C1,
    previous) when black/white are set; then x vertex colour."""
    stages=[]
    for i in range(count):
        t=(transparent>>i)&1
        if i==0:stages.append(stage((8,15,15,15),(4 if t else 3,7,7,7),slot=0))
        else:stages.append(stage((0,8,14,15),(0,4 if t else 3,6,7),slot=i,ks=0x20-i*4,ka=0x22-i*4))
    if ramp:stages.append(stage((2,4,0,15),(1,2,0,7)))
    if color:stages.append(stage((15,0,10,15),(7,0,5,7),raster=COLOR0A0))
    return stages

def programs():
    """(name, stages, fixed registers) in table order (flat_programs.hpp)."""
    yield 'fill',fill(),{}
    for ramp in (0,1):yield f'font ramp={ramp}',font(ramp),{}
    for count in (1,2,3):
        for transparent in range(1<<count):
            for ramp in (0,1):
                for color in (0,1):
                    # REG2 is white in setTevMode (the opaque image's alpha A2).
                    yield f'picture count={count} transparent={transparent} ramp={ramp} color={color}',picture(count,transparent,ramp,color),{2:(255,255,255,255)}

def material(stages,rng,fixed):
    m=copy.deepcopy(template());m['stages']=stages
    m['textures']=[0,1,2]+[None]*5;m['generators']=[(1,4,60,255)]*3   # MTX2x4, TEX0, identity
    m['registers']=[tuple(rng.randrange(256) for _ in range(4)) for _ in range(3)]+[(0,0,0,255)]
    m['konst']=[tuple(rng.randrange(256) for _ in range(4)) for _ in range(4)]
    for register,value in fixed.items():m['registers'][register]=value
    # Blending as the 2D contexts leave it; the program carries no pixel state.
    m['states']=dict(m['states'],blend=(1,4,5,3))
    return m

def lower(name,stages,fixed,rng,trials):
    record,receipt=compile_material(material(stages,rng,fixed),allow_normalized_arithmetic=True,preserve_color_parameters=True,allow_native_temporaries=True)
    bindings=[(b['image'],b['coordinate']) for b in receipt['bindings']]
    # Unit n samples map n through coordinate n (compileNative's contract).
    assert bindings==[(n,n) for n in range(len(bindings))],(name,bindings)
    assert 1<=len(record['stages'])<=6,(name,len(record['stages']))
    worst=[F(0),F(0)]
    for _ in range(trials):
        m=material(stages,rng,fixed)
        pick=lambda:F(rng.choice([rng.randrange(256),0,255,128,127]),255)
        samples={(n,n):[pick() for _ in range(4)] for n in range(3)};primary=[pick() for _ in range(4)]
        for quantize in (0,1):
            expected=gx_eval(m,samples,primary,bool(quantize))
            got=native_eval(wire(record,m),receipt['bindings'],samples,primary,bool(quantize))
            worst[quantize]=max(worst[quantize],max(abs(x-y) for x,y in zip(expected,got))*255)
    # Exact on fractions; with every stage rounded to bytes, one byte at most.
    assert worst[0]==0 and worst[1]<=1,(name,float(worst[0]),float(worst[1]))
    return record,len(bindings),worst

SOURCE={'primary':'primary','texture0':'texture0','texture1':'texture1','texture2':'texture2','constant':'constant','previous':'previous','buffer':'buffer'}
def cpp_stage(s):
    def sources(lane):return ','.join('S::'+SOURCE[x] for x in s[lane])
    def operands(lane,kind):return ','.join(kind+'::'+x for x in s[lane+'_operand'])
    bindings=s.get('constant_bindings',[0,0,0,0])
    return ('{{{'+sources('rgb')+'}},{{'+sources('alpha')+'}},{{'+operands('rgb','CO')+'}},{{'+operands('alpha','AO')+'}},'
            'C::'+s['rgb_function']+',C::'+s['alpha_function']+','+f'0x{s["constant"]:08x}u,'+'{{'+','.join(str(b) for b in bindings)+'}},'
            +str(s['rgb_scale'])+','+str(s['alpha_scale'])+'}')

def generate(trials):
    rng=random.Random(2027);rows=[];lines=[]
    for name,stages,fixed in programs():
        record,units,worst=lower(name,stages,fixed,rng,trials)
        rows.append((name,len(record['stages']),units,float(worst[1])))
        body=',\n     '.join(cpp_stage(s) for s in record['stages'])
        lines.append(f'    // {name}: {len(stages)} source stages -> {len(record["stages"])} native, {units} unit(s)\n'
                     f'    {{{{{{{body}}}}},{len(record["stages"])},{(1<<units)-1},false,{record.get("buffer_rgb_mask",0)},{record.get("buffer_alpha_mask",0)},0x{record.get("buffer_color",0):08x}u}},')
    text=('// Generated by Tools/3ds/native_flat_programs.py from the fixed 2D looks\n'
          '// (J2D fills, J2DPicture::setTevMode, JUTResFont::setGX); do not edit.\n'
          '// Parameters: vectors 0-2 = colour registers C0-C2, 3-6 = konst K0-K3\n'
          '// (contracts.hpp MaterialParameters; flat_programs.hpp fills them).\n'
          '// Checked against the GX TEV reference: exact on fractions, at most one\n'
          '// byte with every stage rounded to bytes.\n'
          +'\n'.join(lines)+'\n')
    return text,rows

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    group=parser.add_mutually_exclusive_group(required=True);group.add_argument('--write',action='store_true');group.add_argument('--check',action='store_true')
    parser.add_argument('--trials',type=int,default=200)
    args=parser.parse_args()
    text,rows=generate(args.trials)
    if args.write:OUTPUT.write_text(text)
    else:assert OUTPUT.read_text()==text,'flat_programs.inc is stale: run native_flat_programs.py --write'
    print(f'{len(rows)} programs, native stages {min(r[1] for r in rows)}-{max(r[1] for r in rows)}, worst rounded byte error {max(r[3] for r in rows)}')
if __name__=='__main__':main()
