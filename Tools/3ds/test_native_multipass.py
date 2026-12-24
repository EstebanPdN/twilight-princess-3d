#!/usr/bin/env python3
"""Exact multipass lowering of opaque materials over the one-pass limits
(more than three texture units or more than six combiner stages) in
j3d_native_materials.py.

The stage lists are the disc's own: the spirits (Seirei/seiC, 20 materials),
Ganon (gnd and the Demo27-32 cutscene models, 14), the Demo26/27 bousou
models (9), Zelda's cutscene models (zelRf/zelRo/zelRs, 6), Hzelda (4), the
volcano lava (yougan/m_volcbom, 2), F_SP112 R01_00 and the Kakariko bridge.
Each case runs with live colour parameters, as the game converts them,
against the GX TEV byte reference of test_native_tev_lowering. Every native
pass is evaluated with each combiner stage rounded to bytes; the passes are
then composed with the framebuffer blender on bytes:
  add F+P, subtract F-P (clamped), multiply F*P, multiply2 F*P+P*F,
each blender product rounded to a byte (the blender's own rounding is not
modelled bit for bit: one byte per product is allowed for it).
Also checked: fog only on the last pass (fog_after), the first pass keeps
the authored depth/alpha state, later passes use equal depth without
writes, the material bank stores fog_after as version 3. Translucent (or
no-depth-write) materials go straight into the picture where their alpha
allows it (direct route, version 5 bank): alpha test, fog and blender of
every pass on bytes over random backgrounds must give the GX TEV output
fogged, tested and blended once. The others take the intermediate route:
passes blended on bytes into the intermediate colour must give the GX TEV
output that the composite then samples with the authored state (version 4
bank)."""
from pathlib import Path
from concurrent.futures import ProcessPoolExecutor
import argparse,copy,hashlib,json,random
from fractions import Fraction as F
from j3d_native_materials import ALPHA_TESTS,alpha_test,compile_material,predicate,Unsupported
from native_material_pack import compile_materials
from native_model_plan import compile_plan
from test_native_tev_lowering import gx_eval,native_eval,template,wire
ROOT=Path(__file__).resolve().parents[2]

# (rgb, rgb_op, alpha, alpha_op, texture slot = coordinate, raster, konst colour, konst alpha)
SPIRIT=[((4,14,8,15),(0,0,0,1,3),(7,7,7,7),(0,0,0,1,0),0,4,13,31),
        ((8,13,12,15),(8,3,0,1,0),(7,7,7,7),(0,0,0,1,0),3,4,12,28),
        ((6,8,0,15),(0,0,0,1,3),(7,7,7,7),(0,0,0,1,0),1,4,12,28),
        ((15,14,8,15),(0,0,0,1,0),(7,7,7,7),(0,0,0,1,0),4,4,15,31),
        ((8,13,0,6),(8,3,0,1,0),(6,7,7,7),(0,0,0,1,0),2,4,12,31)]
GANON=[((15,10,8,4),(0,0,0,1,0),(7,7,7,7),(0,0,0,1,0),2,4,12,28),
       ((15,8,0,15),(0,0,2,1,0),(7,7,7,7),(0,0,0,1,0),0,255,12,28),
       ((15,10,8,0),(0,0,0,1,0),(6,7,7,7),(0,0,0,1,0),1,4,12,31),
       ((8,0,11,15),(0,0,0,1,0),(0,7,7,7),(0,0,0,1,0),3,4,12,31),
       ((15,8,0,15),(0,0,0,1,0),(7,4,0,7),(0,0,0,1,0),4,255,12,28)]
BOUSOU=[((14,12,8,2),(0,0,1,1,0),(7,6,4,7),(0,0,0,1,0),0,255,12,31),
        ((15,8,0,15),(0,0,2,1,0),(0,7,7,7),(0,0,0,1,0),2,4,13,28),
        ((4,14,0,15),(0,0,0,1,0),(0,7,7,7),(0,0,0,1,0),255,255,13,28),
        ((15,14,8,0),(0,0,0,1,0),(0,7,7,7),(0,0,0,1,0),1,255,14,28),
        ((15,6,8,0),(0,0,0,1,0),(0,7,7,7),(0,0,0,1,0),3,255,13,28)]
ZELDA=[((14,8,10,2),(0,0,2,1,0),(7,6,4,7),(0,0,0,1,0),0,4,12,31),
       ((15,4,8,15),(0,0,0,1,3),(0,7,7,7),(0,0,0,1,0),1,255,12,28),
       ((8,13,6,0),(8,3,0,1,0),(0,7,7,7),(0,0,0,0,0),1,255,12,28)]
HZELDA=[((14,10,8,4),(0,0,0,1,3),(7,7,7,7),(0,0,0,1,0),2,4,12,28),
        ((8,15,15,15),(0,0,0,1,0),(7,7,7,7),(0,0,0,1,0),0,255,12,28),
        ((0,8,14,15),(0,0,0,1,0),(6,7,7,7),(0,0,0,1,0),3,4,29,31),
        ((15,0,6,15),(0,0,0,1,0),(6,7,7,7),(0,0,0,1,0),2,255,12,31),
        ((15,10,8,0),(0,0,2,1,0),(6,7,7,7),(0,0,0,0,0),1,4,12,31)]

LAVA=[((14,2,11,3),(0,0,0,1,0),(7,7,7,6),(0,0,0,1,0),255,4,12,0),
      ((15,0,8,15),(0,0,2,1,0),(7,6,5,4),(1,0,2,1,0),0,4,13,4),
      ((15,8,1,0),(0,0,1,1,0),(7,7,7,7),(0,0,0,1,0),1,4,12,28),
      ((15,0,10,15),(0,0,2,1,0),(7,7,7,7),(0,1,1,1,0),255,4,13,28),
      ((15,8,0,15),(0,0,0,1,0),(7,4,0,7),(0,0,0,1,0),3,4,12,28),
      ((15,15,15,0),(0,0,0,1,0),(7,4,0,7),(0,0,0,1,0),2,4,12,28)]
ROOM=[((15,8,10,15),(0,0,0,1,0),(4,7,6,5),(0,0,0,1,0),0,4,0,31),
      ((12,14,12,8),(0,0,0,1,3),(7,7,7,0),(0,0,0,1,0),1,4,17,31),
      ((15,8,0,15),(0,0,0,1,0),(7,7,7,0),(0,0,0,1,0),2,4,12,0),
      ((14,6,0,2),(0,0,2,1,0),(7,7,7,0),(0,0,0,1,0),255,255,12,0),
      ((4,0,1,15),(0,0,0,0,0),(7,7,7,0),(0,0,0,1,0),255,4,0,28)]
BRIDGE=[((15,8,10,15),(0,0,1,1,0),(7,5,4,7),(0,0,0,1,0),0,4,0,0),
        ((15,12,14,8),(0,0,0,1,3),(7,7,7,0),(0,0,0,0,0),1,255,17,28),
        ((14,6,0,2),(0,0,0,1,0),(7,6,0,7),(0,0,0,0,0),255,255,12,31),
        ((15,8,0,0),(0,0,0,1,0),(7,4,0,7),(0,0,0,0,0),2,4,27,27),
        ((15,15,15,0),(0,0,0,1,0),(7,4,0,7),(0,0,0,0,0),3,4,23,23)]
BQ=[((14,8,10,2),(0,0,2,1,3),(7,6,4,7),(0,0,0,1,0),0,4,12,31),
    ((8,14,6,15),(8,3,0,1,3),(0,7,7,7),(0,0,0,0,0),2,4,30,28),
    ((14,8,10,2),(0,0,2,1,2),(0,7,7,7),(0,0,0,0,0),1,4,12,28),
    ((8,14,12,15),(8,3,0,0,0),(0,7,7,7),(0,0,0,0,0),2,4,29,28),
    ((4,6,0,15),(0,0,0,1,0),(0,7,7,7),(0,0,0,0,0),255,4,12,28)]

def material(stages,alpha_test=(7,0,1,7,0),fog=True,blend=(0,1,0)):
    m=template()
    slots=sorted({s[4] for s in stages if s[4]<8})
    m['textures']=[n if n in slots else None for n in range(8)]
    m['generators']=[(1,4,60,255)]*(max(slots)+1)
    m['stages']=[{'rgb':rgb,'rgb_op':rop,'alpha':alpha,'alpha_op':aop,'texture_slot':slot,'coordinate':slot,'raster':raster,
                  'raster_swap':(0,1,2,3),'texture_swap':(0,1,2,3),'konst_color_selector':ks,'konst_alpha_selector':ka}
                 for rgb,rop,alpha,aop,slot,raster,ks,ka in stages]
    states=dict(m['states']);states['blend']=tuple(blend)+(3,);states['alpha']=tuple(alpha_test)+(255,255,255)
    states['fog']=(2 if fog else 0,)+states['fog'][1:];m['states']=states
    return m

def build(m):
    return compile_material(m,allow_normalized_arithmetic=True,preserve_color_parameters=True,allow_native_temporaries=True,allow_multipass=True)

def byte(v):return F(round(v*255),255)

def compose(m,record,row,samples,primary):
    """The target after every pass, on bytes: (rgb, alpha of the first pass)."""
    first=native_eval(wire(record,m),row['bindings'],samples,primary,True);target=first[:3]
    for extra in row['passes']:
        p=native_eval(wire(extra['record'],m),extra['bindings'],samples,primary,True)[:3];op=extra['operation']
        if op=='add':target=[min(F(1),f+x) for f,x in zip(target,p)]
        elif op=='subtract':target=[max(F(0),f-x) for f,x in zip(target,p)]
        elif op=='multiply':target=[byte(f*x) for f,x in zip(target,p)]
        else:target=[min(F(1),2*byte(f*x)) for f,x in zip(target,p)]
    return target,first[3]

def check_states(record,row,m):
    passes=row['passes'];assert passes,'Expected a multipass material'
    fog=bool(m['states']['fog'][0])
    assert not record['requires_fog'] and 'fog_after' not in record and record['depth_write'] and record['depth']=='greaterEqual'
    for n,extra in enumerate(passes):
        r=extra['record'];last=n==len(passes)-1
        assert r['id']==m['id']|(n+1)<<16 and r['depth']=='equal' and r['depth_test'] and not r['depth_write'] and not r['alpha_write'] and r['alpha']=='always'
        assert r['requires_fog']==(fog and last) and r.get('fog_after',False)==(fog and last),(n,r)
    bank=compile_materials([record]+[p['record'] for p in passes])
    assert int.from_bytes(bank[8:12],'little')==(3 if fog else 2)

def run(name,stages,alpha_test=(7,0,1,7,0),*,rng,rounds=24,draws=64):
    worst=F(0);cases=0;counts=set()
    for fog in (True,False):
        for _ in range(rounds//2):
            m=material(stages,alpha_test,fog)
            m['registers']=[tuple(rng.randrange(256) for _ in range(4)) for _ in range(4)]
            m['konst']=[tuple(rng.randrange(256) for _ in range(4)) for _ in range(4)]
            record,row=build(m);check_states(record,row,m);counts.add(1+len(row['passes']))
            assert not row['approximations'],row['approximations']
            for _ in range(draws):
                pick=lambda:F(rng.choice([rng.randrange(256),0,255,127,128,129]),255)
                samples={(n,n):[pick() for _ in range(4)] for n in range(8)}
                primary=[pick() for _ in range(4)]
                expected=gx_eval(m,samples,primary,True)
                rgb,alpha=compose(m,record,row,samples,primary)
                error=max(abs(x-y) for x,y in zip(expected,rgb+[alpha]))*255
                worst=max(worst,error);cases+=1
    return {'cases':cases,'passes':sorted(counts),'worst_bytes':float(worst)}

# Four texture alphas and colours: neither lane fits three units, so the
# intermediate route splits both (colour passes, then alpha passes).
ALPHA4=[((15,8,10,15),(0,0,0,1,0),(7,4,5,7),(0,0,0,1,0),0,4,12,28),
        ((15,8,0,15),(0,0,0,1,0),(7,4,0,7),(0,0,0,1,0),1,255,12,28),
        ((15,8,0,15),(0,0,0,1,0),(7,4,0,7),(0,0,0,1,0),2,255,12,28),
        ((15,8,0,15),(0,0,0,1,0),(7,4,0,7),(0,0,0,1,0),3,255,12,28)]

def blend_lane(src,dst,s_all,d_all,equation,source,destination,alpha_lane):
    """One lane of the PICA blender on bytes (each product rounded)."""
    def factor(name):
        return {'one':F(1),'zero':F(0),'sourceColor':src,'destinationColor':dst,
                'sourceAlpha':s_all[3],'destinationAlpha':d_all[3],
                'oneMinusSourceAlpha':1-s_all[3],'oneMinusDestinationAlpha':1-d_all[3]}[name]
    a,b=byte(src*factor(source)),byte(dst*factor(destination))
    return min(F(1),a+b) if equation=='add' else max(F(0),b-a)

def intermediate_compose(m,record,row,samples,primary):
    """The intermediate colour after every pass (what the composite samples)."""
    target=None
    for rec,bindings in [(record,row['bindings'])]+[(x['record'],x['bindings']) for x in row['passes'] if x['operation']!='composite']:
        p=native_eval(wire(rec,m),bindings,samples,primary,True);b=rec['custom_blend']
        d=target or [F(0)]*4
        new=[blend_lane(p[n],d[n],p,d,b['color'],b['color_source'],b['color_destination'],False) if rec['color_write'] else d[n] for n in range(3)]
        new.append(blend_lane(p[3],d[3],p,d,b['alpha'],b['alpha_source'],b['alpha_destination'],True) if rec['alpha_write'] else d[3])
        if target is None:assert rec['color_write'],'The first pass leaves the colour undefined'
        target=new
    return target

def intermediate(name,stages,blend,depth_write,*,rng,rounds=12,draws=48):
    """Translucent (or no depth write) materials: passes into the intermediate,
    then one composite with the authored state."""
    worst=F(0);cases=0;counts=set()
    for fog in (True,False):
        for _ in range(rounds//2):
            m=material(stages,fog=fog,blend=blend)
            m['states']=dict(m['states']);m['states']['depth']=(1,3,int(depth_write))
            m['registers']=[tuple(rng.randrange(256) for _ in range(4)) for _ in range(4)]
            m['konst']=[tuple(rng.randrange(256) for _ in range(4)) for _ in range(4)]
            record,row=build(m);assert row.get('route')=='intermediate',row
            passes=row['passes'];composite=passes[-1]['record']
            assert passes[-1]['operation']=='composite' and composite['id']==m['id']|7<<16 and composite['route']=='composite'
            assert composite['images']==[0,0,0] and len(composite['stages'])==1 and composite['requires_fog']==fog and composite['depth_write']==bool(depth_write)
            assert record['route']=='intermediate_first' and not record['depth_write'] and record['alpha']=='always' and not record['requires_fog']
            for k,extra in enumerate(passes[:-1],1):
                r=extra['record'];assert r['id']==m['id']|k<<16 and r['route']=='intermediate' and not r['depth_write'] and r['alpha']=='always' and not r['requires_fog']
                assert r['depth']==composite['depth'] and r['depth_test']==composite['depth_test']
            assert len(passes)<=7 and not row['approximations'],row['approximations']
            counts.add(len(passes))
            bank=compile_materials([record]+[x['record'] for x in passes])
            assert int.from_bytes(bank[8:12],'little')==4
            for _ in range(draws):
                pick=lambda:F(rng.choice([rng.randrange(256),0,255,127,128,129]),255)
                samples={(n,n):[pick() for _ in range(4)] for n in range(8)}
                primary=[pick() for _ in range(4)]
                expected=gx_eval(m,samples,primary,True)
                got=intermediate_compose(m,record,row,samples,primary)
                worst=max(worst,max(abs(x-y) for x,y in zip(expected,got))*255);cases+=1
    return {'cases':cases,'passes':sorted(counts),'worst_bytes':float(worst)}

# Composite evaluation (j3d_native_materials INTERMEDIATE_IMAGE): the disc's
# own stage lists, generators and texture slots. Kytag09 m_twfilmcastle
# material 3: a signed alpha sum over two projected samples of one image;
# the Demo28_01/Demo33_02 Ganon materials 2-4: an interpolation by the sum of
# two projected images, then an environment map and the lit colour.
# (rgb, rgb_op, alpha, alpha_op, texture slot, coordinate, raster, konst colour, konst alpha)
FILM=dict(textures=[0,0,0],generators=[(0,0,30,255),(0,0,33,255),(1,4,36,255)],blend=(1,4,5),depth=(1,3,1),alpha=(7,0,1,7,0),
          stages=[((15,15,15,15),(1,0,0,1,0),(7,4,5,7),(0,0,1,1,0),0,0,4,13,0),
                  ((15,15,15,15),(1,0,0,1,0),(0,7,4,5),(0,2,1,1,0),1,1,4,13,0)])
GANON_HEAD=[((15,15,15,15),(0,0,0,1,0),(4,7,7,7),(0,0,0,1,0),0,0,4,12,28),
            ((8,15,15,15),(0,0,0,1,0),(0,7,7,7),(0,0,0,1,0),1,1,4,12,28),
            ((8,15,15,0),(0,0,0,1,0),(7,6,4,0),(1,0,0,1,0),2,2,255,12,29),
            ((14,4,0,15),(0,0,0,1,0),(0,7,7,7),(0,0,0,0,0),255,255,255,14,31)]
GANON_GENERATORS=[(1,4,30,255),(0,0,33,255),(0,0,36,255),(0,0,39,255),(1,1,42,255)]
GANON_COMPOSITE={
    'ganon_material2':GANON_HEAD+[((8,15,15,0),(1,0,0,1,0),(0,7,7,7),(0,0,0,1,0),4,4,255,12,30),
                                  ((15,10,0,15),(0,0,1,1,0),(5,7,7,0),(0,0,0,1,0),255,255,4,12,28)],
    'ganon_material3':GANON_HEAD+[((0,15,15,15),(0,0,1,1,0),(0,7,7,7),(0,0,0,1,0),4,4,255,12,30)],
    'ganon_material4':GANON_HEAD+[((8,15,15,0),(1,0,1,1,0),(0,7,7,7),(0,0,0,1,0),4,4,255,12,30)]}

# Direct route: the disc's materials that used to need the intermediate:
# (route, passes) with fog (a stage less for each colour pass), without fog,
# the material. Lanayru and Eldin (Demo20_01, Demo28_03) draw after a
# depth-only pass, without writing depth, and skip alpha 0.
SEIREI=[((4,14,8,15),(0,0,0,1,3),(7,7,7,7),(0,0,0,1,0),0,0,4,13,31),
        ((8,13,12,15),(8,3,0,1,0),(7,7,7,7),(0,0,0,1,0),3,3,4,12,28),
        ((6,8,0,15),(0,0,0,1,3),(7,7,7,7),(0,0,0,1,0),1,1,4,12,28),
        ((15,14,8,15),(0,0,0,1,0),(7,7,7,7),(0,0,0,1,0),4,4,4,15,31),
        ((8,13,0,6),(8,3,0,1,0),(6,7,7,7),(0,0,0,1,0),2,2,4,12,31)]
SEIREI_GENERATORS=[(1,4,60,255)]*4+[(1,4,42,255),(1,4,45,255),(1,4,60,255)]
EYE=((0,15,15,15),(0,0,0,1,0),(7,0,4,7),(0,0,0,1,0),5,5,4,12,28)
VISIBLE=(4,0,1,4,0);ALWAYS=(7,0,1,7,0);HALF_ALPHA=(4,128,0,7,0)
MIDNA_GENERATORS=[(1,4,30,255),(1,4,33,255),(1,4,36,255),(1,5,39,255),(1,4,42,255)]
WINDOW=[((15,15,15,12),(0,0,0,1,0),(4,7,7,7),(0,0,0,1,0),3,3,4,12,28),
        ((15,15,15,12),(0,0,0,1,3),(7,4,0,0),(0,0,0,1,3),4,4,4,12,28)]
DIRECT={
    'lanayru':(*[('repeat',2)]*2,dict(textures=[1,2,3,4,5],generators=SEIREI_GENERATORS[:5],blend=(1,4,5),depth=(1,3,0),alpha=VISIBLE,stages=SEIREI)),
    'eldin':(*[('target',2)]*2,dict(textures=[10,2,3,4,9,6,5],generators=SEIREI_GENERATORS,blend=(1,4,5),depth=(1,3,0),alpha=VISIBLE,
        stages=[SEIREI[0][:2]+((4,7,6,7),)+SEIREI[0][3:],*SEIREI[1:],EYE])),
    'demo09_spirit':(*[('target',2)]*2,dict(textures=[4,5,6,7,8,9,2],generators=SEIREI_GENERATORS,blend=(1,4,5),depth=(1,3,1),alpha=ALWAYS,stages=SEIREI+[EYE])),
    'princess_midna_body':(*[('target',2)]*2,dict(textures=[21,22,23,14,15],generators=MIDNA_GENERATORS,blend=(1,4,5),depth=(1,3,1),alpha=HALF_ALPHA,
        stages=WINDOW+[((15,10,8,4),(0,0,0,1,0),(7,7,7,7),(0,0,0,1,0),2,2,4,12,31),((15,8,0,15),(0,0,2,1,0),(7,7,7,7),(0,0,0,1,0),0,0,255,12,31),
                       ((15,10,8,0),(0,0,0,1,0),(7,6,3,7),(0,0,0,1,0),1,1,4,12,31),((12,15,7,0),(0,0,0,1,0),(0,7,3,0),(0,0,0,1,0),4,4,4,12,28)])),
    'princess_midna_hair':(('alpha',3),('target',2),dict(textures=[19,20,14,15],generators=[(1,4,60,255),(1,4,60,255),(1,5,36,255),(1,4,39,255)],blend=(1,4,5),depth=(1,3,1),alpha=HALF_ALPHA,
        stages=[((15,15,15,12),(0,0,0,1,0),(7,7,7,4),(0,0,0,1,0),2,2,4,12,31),((15,15,15,12),(0,0,0,1,3),(7,4,0,0),(0,0,0,1,3),3,3,4,12,31),
                ((14,8,10,2),(0,0,2,1,0),(7,6,3,7),(0,0,0,1,0),0,0,4,12,31),((0,4,8,15),(0,0,0,1,0),(7,6,0,7),(0,0,0,1,0),1,1,4,12,31),
                ((12,15,7,0),(0,0,0,1,0),(0,7,3,0),(0,0,0,1,0),3,3,4,12,28)])),
    'zant_circle':(*[('alpha',2)]*2,dict(textures=[0,4,5,4,3],generators=[(1,4,30,255),(1,5,60,255),(1,5,60,255),(1,5,60,255),(1,4,42,255)],blend=(1,4,5),depth=(1,3,0),alpha=(7,64,0,7,0),
        stages=[((8,15,15,15),(0,0,0,0,0),(4,7,7,7),(0,0,0,0,0),0,0,255,31,31),((15,0,8,15),(0,0,0,0,0),(7,7,7,7),(0,0,0,0,0),2,2,255,31,31),
                ((15,14,8,0),(0,0,0,1,0),(7,6,4,7),(0,0,0,1,0),3,3,4,7,29),((6,4,0,15),(0,0,0,0,0),(7,0,4,7),(0,0,0,0,0),4,4,4,12,28)])),
    'faron_mist':(*[('alpha',3)]*2,dict(textures=[0,1,2,3],generators=[(0,0,30,255),(1,4,33,255),(1,4,36,255),(1,4,39,255)],blend=(1,4,5),depth=(1,3,0),alpha=(7,50,0,7,58),
        stages=[((8,15,15,15),(0,0,0,1,0),(7,5,4,7),(0,0,0,1,0),1,1,4,12,0),((15,0,8,15),(0,0,0,1,0),(7,5,4,0),(0,0,0,1,0),2,2,4,12,0),
                ((6,4,0,15),(0,0,0,0,0),(7,2,0,7),(0,0,0,1,0),1,1,4,12,28),((15,12,0,15),(0,0,0,1,0),(7,4,0,7),(0,0,0,1,0),3,3,4,12,28),
                ((0,15,15,15),(0,0,0,1,0),(7,4,0,7),(0,0,0,1,0),0,0,4,12,28)])),
    'magnet_field':(*[('alpha',3)]*2,dict(textures=[0,1,0,2],generators=[(1,4,30,255),(1,4,33,255),(1,4,36,255),(1,1,39,255)],blend=(1,4,1),depth=(1,3,0),alpha=(6,0,0,7,0),
        stages=[((8,15,15,15),(0,0,0,1,0),(4,7,7,7),(0,0,0,1,0),0,0,4,12,28),((12,15,15,15),(0,0,0,0,0),(7,0,4,7),(0,0,0,0,0),2,2,4,12,28),
                ((14,15,15,15),(0,0,0,0,0),(7,4,0,7),(0,0,0,0,0),1,1,4,13,28),((0,15,15,15),(0,0,0,0,0),(7,4,0,7),(0,0,0,0,0),3,3,4,12,28)])),
    'water_column':(*[('repeat',3)]*2,dict(textures=[0,1,1,2,3],generators=[(1,1,30,255),(1,4,33,255),(1,4,36,255),(1,4,39,255),(1,4,42,255)],blend=(1,4,5),depth=(1,3,1),alpha=ALWAYS,
        stages=[((14,15,8,15),(0,0,0,1,0),(3,7,7,4),(0,0,0,1,0),3,3,4,6,0),((14,4,8,0),(0,0,0,1,0),(7,7,7,0),(0,0,0,1,0),1,1,4,13,0),
                ((10,15,8,0),(0,0,0,1,0),(7,7,7,0),(0,0,0,1,0),0,0,4,14,31),((12,15,8,0),(0,0,0,1,0),(7,7,7,0),(0,0,0,1,0),4,4,4,0,30),
                ((10,15,8,0),(0,0,0,1,0),(7,7,7,0),(0,0,0,1,0),0,0,4,0,31)]))}

def passes_test(name,reference,alpha):return predicate(ALPHA_TESTS.index(name),round(alpha*255),reference)

def fogged(rgb,factor,color):return [byte(c*(1-factor)+f*factor) for c,f in zip(rgb,color)]

def direct_compose(m,record,row,samples,primary,background,factor,color):
    """The picture after every direct pass over a background: alpha test,
    fog stage and blender of each pass on bytes. Also the passes' colour
    sum before any clamp (GX clamps it once, before fog and blend)."""
    target=list(background);total=[F(0)]*3;drawn=True
    for rec,bindings in [(record,row['bindings'])]+[(x['record'],x['bindings']) for x in row['passes']]:
        p=native_eval(wire(rec,m),bindings,samples,primary,True);b=rec['custom_blend']
        if not rec.get('alpha_test_depth_only') and not passes_test(rec['alpha'],rec['alpha_reference'],p[3]):
            if rec['depth_write']:drawn=False
            continue
        if rec['depth']=='equal' and not drawn:continue
        if rec.get('color_write',True):total=[x+y for x,y in zip(total,p)]
        if rec['requires_fog']:p[:3]=fogged(p[:3],factor,[F(0)]*3 if rec.get('fog_black') else color)
        new=[blend_lane(p[n],target[n],p,target,b['color'],b['color_source'],b['color_destination'],False) if rec.get('color_write',True) else target[n] for n in range(3)]
        new.append(blend_lane(p[3],target[3],p,target,b['alpha'],b['alpha_source'],b['alpha_destination'],True) if rec.get('alpha_write',True) else target[3])
        target=new
    return target[:3],total

def direct(name,with_fog,without,spec,*,rng,rounds=16,draws=64):
    """One material of the direct route against GX: one TEV output, tested,
    fogged and blended once."""
    worst=F(0);excess=F(0);cases=clamped=0
    pick=lambda:F(rng.choice([rng.randrange(256),0,255,127,128,129]),255)
    destination={1:lambda a:F(1),5:lambda a:1-a}[spec['blend'][2]]
    pairs={(spec['textures'][slot],coordinate) for _,_,_,_,slot,coordinate,*_ in spec['stages'] if slot<255}
    for fog,(route,count) in ((True,with_fog),(False,without)):
        program=None
        for turn in range(rounds//2):
            m=disc_material(spec);states=dict(m['states'],fog=(2 if fog else 0,)+m['states']['fog'][1:]);m['states']=states
            m['registers']=[tuple(rng.randrange(256) for _ in range(4)) for _ in range(4)]
            m['konst']=[tuple(rng.randrange(256) for _ in range(4)) for _ in range(4)]
            # The program does not depend on the live colours: compiled twice
            # with different ones, then only evaluated.
            if turn<2:
                built=build(m);assert program is None or program==built,name;program=built
            record,row=program;passes=row['passes'];test,reference=alpha_test(states['alpha'])
            for _ in range(draws):
                samples={pair:[pick() for _ in range(4)] for pair in pairs};primary=[pick() for _ in range(4)]
                background=[pick() for _ in range(4)];factor=pick() if fog else F(0);color=[pick() for _ in range(3)]
                source=gx_eval(m,samples,primary,True);a=source[3];expected=background[:3]
                if passes_test(test,reference,a):expected=[min(F(1),byte(c*a)+byte(d*destination(a))) for c,d in zip(fogged(source[:3],factor,color),background)]
                got,total=direct_compose(m,record,row,samples,primary,background,factor,color)
                for x,y,t in zip(expected,got,total):
                    # A sum past 1 keeps its excess (GX clamps it before fog
                    # and blend): brighter, by no more than that excess.
                    over=max(F(0),t-1)*a*(1-factor)*255;error=(y-x)*255;clamped+=over>0
                    worst=max(worst,-error,error-over);excess=max(excess,error)
                cases+=1
        writes=bool(spec['depth'][2])
        assert row.get('route')==route and 1+len(passes)==count and not row['approximations'],(name,row.get('route'),1+len(passes),row['approximations'])
        assert record['depth_write']==writes and (record['alpha'],record['alpha_reference'])==(test,reference) and 'later_pass' not in record
        assert record.get('alpha_test_depth_only',False)==(route!='repeat' and not writes and test!='always')
        assert record.get('color_write',True)==(route!='alpha')
        for k,extra in enumerate(passes,1):
            r=extra['record'];mask=extra['operation'].startswith('alpha ')
            assert r['id']==m['id']|k<<16 and r['later_pass'] and not r['depth_write'] and r['depth']==('equal' if writes else record['depth']) and r['cull']==record['cull']
            assert r['color_write']!=mask and r['alpha_write']==mask and r['requires_fog']==(fog and not mask) and r.get('fog_black',False)==(fog and extra['operation']=='add')
        # The fog of every colour pass needs a combiner stage of its own.
        records=[record]+[x['record'] for x in passes]
        assert all(len(r['stages'])<=(5 if r['requires_fog'] else 6) for r in records)
        bank=compile_materials(records);assert int.from_bytes(bank[8:12],'little')==5
    return {'cases':cases,'worst_bytes':float(worst),'clamped':clamped,'largest_excess':float(excess)}

def disc_material(spec):
    m=template()
    m['textures']=list(spec['textures'])+[None]*(8-len(spec['textures']));m['generators']=list(spec['generators'])
    m['stages']=[{'rgb':rgb,'rgb_op':rop,'alpha':alpha,'alpha_op':aop,'texture_slot':slot,'coordinate':coordinate,'raster':raster,
                  'raster_swap':(0,1,2,3),'texture_swap':(0,1,2,3),'konst_color_selector':ks,'konst_alpha_selector':ka}
                 for rgb,rop,alpha,aop,slot,coordinate,raster,ks,ka in spec['stages']]
    states=dict(m['states']);states['blend']=tuple(spec['blend'])+(3,);states['alpha']=tuple(spec['alpha'])+(255,255,255)
    states['depth']=tuple(spec['depth']);m['states']=states
    return m

def composite_case(name,spec,*,rng,rounds=12,draws=64):
    """The intermediate passes, then a composite that finishes the
    expression from the intermediate (unit0) and its own units."""
    worst=F(0);cases=0;counts=set()
    for fog in (True,False):
        for _ in range(rounds//2):
            m=disc_material(spec);m['states']=dict(m['states']);m['states']['fog']=(2 if fog else 0,)+m['states']['fog'][1:]
            m['registers']=[tuple(rng.randrange(256) for _ in range(4)) for _ in range(4)]
            m['konst']=[tuple(rng.randrange(256) for _ in range(4)) for _ in range(4)]
            record,row=build(m);assert row.get('route')=='intermediate',(name,row.get('route'))
            passes=row['passes'];last=passes[-1];composite=last['record']
            assert last['operation']=='composite' and composite['route']=='composite' and composite['images'][0]==0 and composite['requires_fog']==fog
            assert last['bindings'][0]['image']==-1 and last['bindings'][0]['projective'] and not any(b['projective'] for b in last['bindings'][1:])
            assert all(b['image']+1==composite['images'][n] for n,b in enumerate(last['bindings'][1:],1))
            assert len(passes)<=8 and not row['approximations'],row['approximations']
            counts.add(len(passes))
            bank=compile_materials([record]+[x['record'] for x in passes]);assert int.from_bytes(bank[8:12],'little')==4
            pairs={(m['textures'][st['texture_slot']],st['coordinate']) for st in m['stages'] if st['texture_slot']<8}
            for _ in range(draws):
                pick=lambda:F(rng.choice([rng.randrange(256),0,255,127,128,129]),255)
                samples={pair:[pick() for _ in range(4)] for pair in pairs}
                primary=[pick() for _ in range(4)]
                expected=gx_eval(m,samples,primary,True)
                held=intermediate_compose(m,record,row,samples,primary)
                reading=dict(samples);reading[(-1,last['bindings'][0]['coordinate'])]=held
                got=native_eval(wire(composite,m),last['bindings'],reading,primary,True)
                worst=max(worst,max(abs(x-y) for x,y in zip(expected,got))*255);cases+=1
    return {'cases':cases,'passes':sorted(counts),'worst_bytes':float(worst)}

def opaque_without_route():
    """Opaque materials keep version 2/3 banks: no route byte, no composite."""
    record,row=build(material(SPIRIT,fog=False))
    assert 'route' not in record and 'route' not in row and all(x['operation']!='composite' for x in row['passes'])

def plan_versions():
    """Pass slots carry material | k<<16 in a version 3 plan; version 2
    keeps full 32-bit IDs (older runtimes refuse version 3 at the header)."""
    sampler={}
    def plan(schema,material):
        return {'schema':schema,'requirements':['poses'],
                'parts':[{'mesh':1,'material':m,'uniform_slot':n,'sampler_mask':0,'samplers':[sampler]*3,'pass':'opaque'} for n,m in enumerate((7,material))],
                'uniforms':[{'material':m,'anchor':1,'palette':[1],'coordinates':[0,0,0],'color_mask':0} for m in (7,material)]}
    native=compile_plan(plan('dusklight-native-model-plan/3',7|1<<16))
    assert int.from_bytes(native[8:12],'little')==3
    for bad in (1<<16,7|8<<16):
        try:compile_plan(plan('dusklight-native-model-plan/3',bad))
        except ValueError:continue
        raise AssertionError('Invalid pass slot accepted')
    # The composite (pass 7) samples the intermediate on unit 0 with no UV
    # coordinates; any other part needs its coordinates for every sampler.
    composite=plan('dusklight-native-model-plan/3',7|7<<16)
    composite['parts'][1]['sampler_mask']=1;compile_plan(composite)
    for mask,coords in ((0,[0,0,0]),(1,[1,0,0]),(3,[0,0,0])):
        bad=copy.deepcopy(composite);bad['parts'][1]['sampler_mask']=mask;bad['uniforms'][1]['coordinates']=coords
        try:compile_plan(bad)
        except ValueError:continue
        raise AssertionError('Invalid composite part accepted')
    other=plan('dusklight-native-model-plan/3',7|6<<16);other['parts'][1]['sampler_mask']=1
    try:compile_plan(other)
    except ValueError:pass
    else:raise AssertionError('A pass without coordinates accepted')

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args();out=args.output.resolve();out.mkdir(parents=True,exist_ok=True)
    # Independent cases, each with its own seed, on every core.
    groups={'results':{'spirit':(run,SPIRIT),'ganon':(run,GANON,(6,128,0,3,255)),'bousou':(run,BOUSOU),'zelda':(run,ZELDA),'hzelda':(run,HZELDA,(6,128,0,3,255)),
                       'lava':(run,LAVA,(6,50,0,7,0)),'room_f_sp112_r01':(run,ROOM),'bridge':(run,BRIDGE,(6,50,0,7,0)),'bq':(run,BQ)},
            'translucent':{'alpha4_add':(intermediate,ALPHA4,(1,1,1),False)},
            'straight':{name:(direct,*case) for name,case in DIRECT.items()},
            'composites':{'kytag09_film':(composite_case,FILM),
                          **{name:(composite_case,dict(textures=[0,1,2,3,4],generators=GANON_GENERATORS,blend=(0,1,0),depth=(1,3,1),alpha=(6,128,0,3,255),stages=stages)) for name,stages in GANON_COMPOSITE.items()}}}
    with ProcessPoolExecutor() as pool:
        waiting={group:{name:pool.submit(function,name,*rest,rng=random.Random(f'1216 {name}')) for name,(function,*rest) in cases.items()} for group,cases in groups.items()}
        results,translucent,straight,composites=({name:job.result() for name,job in waiting[group].items()} for group in groups)
    opaque_without_route()
    for name,result in results.items():
        # Per-stage byte rounding of x4 stages already gives 2 bytes in one
        # pass (hzelda/zelda with an exact blender); the lava's two doublings
        # (x4 of a rounded product, and GX's own rounding) reach 5. Nothing
        # else may move a byte more.
        assert result['worst_bytes']<=(5 if name=='lava' else 2),(name,result)
    for name,result in translucent.items():assert result['worst_bytes']<=2,(name,result)
    for name,result in straight.items():assert result['worst_bytes']<=2,(name,result)
    for name,result in composites.items():assert result['worst_bytes']<=1,(name,result)
    plan_versions()
    files=[Path(__file__).resolve(),ROOT/'Tools/3ds/j3d_native_materials.py']
    receipt={'status':'pass','results':results,'translucent_intermediate':translucent,'translucent_direct':straight,'composite_evaluation':composites,
        'source_sha256':{str(p.relative_to(ROOT)):hashlib.sha256(p.read_bytes()).hexdigest() for p in files},
        'scope':'GX TEV byte reference against native passes rounded to bytes and composed by a byte blender model; no PICA execution.'}
    (out/'receipt.json').write_text(json.dumps(receipt,indent=2)+'\n')
    print('PASS',json.dumps({**results,**translucent,**straight,**composites}))

if __name__=='__main__':main()
