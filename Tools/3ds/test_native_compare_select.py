#!/usr/bin/env python3
"""Exact compare steps in three native stages, choices by a compare step
pushed into the one operand that differs, and the native complement operand
on stored temporaries (j3d_native_materials.py).

Every case is checked against the GX TEV reference of test_native_tev_lowering
on byte inputs with each native stage rounded to bytes, like the hardware's
8-bit combiner outputs. The three shapes come from disc materials that the
converter used to refuse over the six-stage budget: the dungeon rooms of
D_MN04A/D_MN05A (R50) and D_MN08D (R53), and Midna's cutscene model."""
from pathlib import Path
import argparse,copy,hashlib,json,random
from fractions import Fraction as F
from j3d_native_materials import compile_material,Unsupported,binary,select,greater,const,leaf
from test_native_tev_lowering import gx_eval,native_eval,template,stage,wire
ROOT=Path(__file__).resolve().parents[2]

def base(textures):
    material=template()
    material['generators']=[(1,4+n,60,255) for n in range(textures)]
    material['textures']=list(range(textures))+[None]*(8-textures)
    return material

def build(material):
    return compile_material(material,allow_normalized_arithmetic=True,specialize_initial_constants=True,allow_native_temporaries=True)

def check(material,record,receipt,samples,primary,limit):
    expected=gx_eval(material,samples,primary,True)
    got=native_eval(record,receipt['bindings'],samples,primary,True)
    error=max(abs(x-y) for x,y in zip(expected,got))*255
    assert error<=limit,(material['stages'],samples,primary,record['stages'],expected,got,float(error))
    return float(error)

def compare_steps(rng):
    """(TEX.r > KONST.r) ? 1 : 0 for every texture byte against edge and
    random thresholds: three native stages, no approximation, exact."""
    material=base(1)
    material['stages']=[stage((8,14,12,15),(8,0,0,1,0),(7,7,7,4),(0,0,0,1,0),ks=12)]
    worst=0;cases=0
    for threshold in [0,1,127,128,129,254,255]+[rng.randrange(256) for _ in range(9)]:
        material['konst']=[(threshold,rng.randrange(256),rng.randrange(256),255)]+[(0,0,0,0)]*3
        material['registers']=[(0,0,0,0)]*4
        record,receipt=build(material)
        assert not receipt['approximations'],receipt['approximations']
        assert len(record['stages'])==3,record['stages']
        for value in range(256):
            samples={(0,0):[F(value,255),F(rng.randrange(256),255),F(rng.randrange(256),255),F(255,255)]}
            worst=max(worst,check(material,record,receipt,samples,[F(0)]*3+[F(1)],0));cases+=1
    return cases,worst

def room_choice(rng):
    """R50/R53 room shape: X and Y differ only in their texture and a
    compare step chooses between them. Six native stages after the choice
    moves into the texture operand (previously refused)."""
    material=base(3)
    material['stages']=[
        stage((8,6,12,15),(8,0,0,1,1),(7,7,7,4),(0,0,0,1,0),slot=2),      # C0 = T2.r > C2.r
        stage((8,4,10,15),(0,0,0,1,0),(7,7,7,4),(0,0,0,1,0),slot=0),      # PREV = mix(T0, C1, RAS)
        stage((14,15,15,0),(0,0,2,1,3),(7,7,7,0),(0,0,0,1,0),ks=12),      # C2 = (K + PREV) x4
        stage((8,4,10,15),(0,0,0,1,0),(7,7,7,4),(0,0,0,1,0),slot=1),      # PREV = mix(T1, C1, RAS)
        stage((14,15,15,0),(0,0,2,1,0),(7,7,7,0),(0,0,0,1,0),ks=12),      # PREV = (K + PREV) x4
        stage((6,0,2,15),(0,0,0,1,0),(7,7,7,0),(0,0,0,1,0))]              # mix(C2, PREV, C0)
    worst=0;cases=0
    for _ in range(64):
        material['registers']=[tuple(rng.randrange(256) for _ in range(4)) for _ in range(4)]
        material['konst']=[tuple(rng.randrange(64) for _ in range(4))]+[(0,0,0,0)]*3
        record,receipt=build(material)
        assert not receipt['approximations'],receipt['approximations']
        assert len(record['stages'])<=6
        for _ in range(48):
            pick=lambda:F(rng.choice([rng.randrange(256),0,255,127,128,129]),255)
            samples={(n,n):[pick() for _ in range(4)] for n in range(3)}
            primary=[pick() for _ in range(4)]
            # Two x4 stages: a folded constant and a stage rounding may each
            # move one byte before the last scale (the tev test's rule).
            worst=max(worst,check(material,record,receipt,samples,primary,F(3,2)+1));cases+=1
    return cases,worst

def complement_operand(rng):
    """Midna's alpha shape: R + R*(1-Q) with Q and R computed. The native
    oneMinus operand reads 1-Q from the buffer instead of a stage."""
    material=base(3)
    material['stages']=[
        stage((15,15,15,8),(0,0,0,1,0),(7,7,7,4),(0,0,0,1,1),slot=0),     # A0 = T0.a
        stage((15,15,15,0),(0,0,0,1,0),(7,4,1,1),(0,0,0,1,2),slot=1),     # A1 = Q = A0 + T1.a*A0
        stage((15,15,15,0),(0,0,0,1,0),(7,2,4,7),(0,0,0,1,0),slot=2),     # R = A1*T2.a
        stage((15,15,15,0),(0,0,0,1,0),(0,7,2,0),(0,0,0,1,0)),            # R + R*(1-Q)
        stage((15,15,15,0),(0,0,0,1,0),(7,0,6,7),(0,0,0,1,0),ka=28)]      # * KONST.a
    worst=0;cases=0
    for _ in range(32):
        material['registers']=[tuple(rng.randrange(256) for _ in range(4)) for _ in range(4)]
        # A zero konst alpha would fold the whole lane to a constant.
        material['konst']=[tuple(rng.randrange(1,256) for _ in range(4)) for _ in range(4)]
        record,receipt=build(material)
        assert not receipt['approximations'],receipt['approximations']
        assert len(record['stages'])<=6
        assert any('oneMinusAlpha' in s['alpha_operand'] and 'buffer' in s['alpha'] for s in record['stages']),record['stages']
        for _ in range(48):
            pick=lambda:F(rng.choice([rng.randrange(256),0,255,128]),255)
            samples={(n,n):[pick() for _ in range(4)] for n in range(3)}
            worst=max(worst,check(material,record,receipt,samples,[pick() for _ in range(4)],1));cases+=1
    return cases,worst

def shared_alpha_byte(rng):
    """D_MN04A room shape: a colour stage reading a live colour register and
    another register's alpha (two constants). The second sits in the stage
    constant's alpha byte when the alpha lane leaves it free or uses the same
    value; with a different alpha-lane constant it must not be shared."""
    material=base(1);worst=0;cases=0;shared=0
    for alpha_lane in [(7,7,7,4),(7,4,2,7),(7,4,6,7)]:
        # mix(TEXC, C0, A1); alpha: TEXA, TEXA*A1 (same byte) or TEXA*KONST.a.
        # Five additions after it leave no stage for loading a constant.
        material['stages']=[stage((8,2,5,15),(0,0,0,1,0),alpha_lane,(0,0,0,1,0),ka=28)]+[
            stage((14,15,15,0),(0,0,0,1,0),(7,7,7,0),(0,0,0,1,0),ks=ks) for ks in (12,13,14,15,16)]
        for _ in range(32):
            material['registers']=[tuple(rng.randrange(256) for _ in range(4)) for _ in range(4)]
            material['konst']=[tuple(rng.randrange(40) for _ in range(3))+(rng.randrange(256),) for _ in range(4)]
            try:record,receipt=compile_material(material,allow_normalized_arithmetic=True,preserve_color_parameters=True,allow_native_temporaries=True)
            except Unsupported:
                assert alpha_lane==(7,4,6,7);continue
            assert not receipt['approximations']
            shared+=any(s['rgb_operand'].count('alpha') and 'constant' in s['rgb'] for s in record['stages'])
            for _ in range(32):
                pick=lambda:F(rng.choice([rng.randrange(256),0,255]),255)
                samples={(0,0):[pick() for _ in range(4)]}
                expected=gx_eval(material,samples,[F(0)]*4,True)
                got=native_eval(wire(record,material),receipt['bindings'],samples,[F(0)]*4,True)
                error=max(abs(x-y) for x,y in zip(expected,got))*255
                assert error<=1,(alpha_lane,record['stages'],expected,got)
                worst=max(worst,float(error));cases+=1
    assert shared>=64,shared
    return cases,worst

def selections():
    """select() keeps both sides apart unless exactly one operand differs,
    and binary() accepts only full compare steps."""
    t0,t1=leaf(('texture',0,0),'color'),leaf(('texture',1,1),'color')
    step=greater(leaf(('texture',2,2),'red'),leaf(('parameter',0),'red'))
    assert binary(step) and not binary(t0) and binary(const([0,1,1])) and not binary(const([F(1,2)]*3))
    x=('calc','add',(t0,const([F(1,4)]*3)),2);y=('calc','add',(t1,const([F(1,4)]*3)),2)
    assert select(x,y,step)==('calc','add',(('calc','interpolate',(t1,t0,step),0),const([F(1,4)]*3)),2)
    z=('calc','modulate',(t1,t0),0)
    assert select(x,z,step)==('calc','interpolate',(z,x,step),0)
    assert select(x,x,step) is x
    ramp=('calc','subtract',(t0,t1),2)
    assert not binary(ramp) and not binary(('calc','add',(ramp,ramp),2))

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args();out=args.output.resolve();out.mkdir(parents=True,exist_ok=True)
    rng=random.Random(1216);selections()
    results={'compare_steps':compare_steps(rng),'room_choice':room_choice(rng),'complement_operand':complement_operand(rng),'shared_alpha_byte':shared_alpha_byte(rng)}
    files=[Path(__file__).resolve(),ROOT/'Tools/3ds/j3d_native_materials.py']
    receipt={'status':'pass','cases':{k:v[0] for k,v in results.items()},'worst_bytes':{k:v[1] for k,v in results.items()},
        'source_sha256':{str(p.relative_to(ROOT)):hashlib.sha256(p.read_bytes()).hexdigest() for p in files},
        'scope':'GX TEV byte reference against native combiners rounded to bytes; no PICA execution.'}
    (out/'receipt.json').write_text(json.dumps(receipt,indent=2)+'\n')
    print('PASS',json.dumps(receipt['cases']),'worst bytes',json.dumps(receipt['worst_bytes']))

if __name__=='__main__':main()
