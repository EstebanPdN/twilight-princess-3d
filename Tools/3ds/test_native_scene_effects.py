"""Regression checks against your unmodified disc, without a GPU."""
import argparse
import math
import random
from fractions import Fraction as F
from pathlib import Path
from test_native_source_defaults import load
from j3d_material_source import materials
from j3d_native_materials import convert
from j3d_native_model import assemble
from test_native_tev_lowering import gx_eval, native_eval, wire
from native_model_plan import compile_plan
from native_refraction_mesh import subdivide

def programs(data):
    _, doc=convert(data,allow_normalized_arithmetic=True,preserve_color_parameters=True,
                   allow_native_temporaries=True,allow_multipass=True)
    assert all(m['status']!='refused' for m in doc['materials'])
    return doc['records'],doc['materials']

def plan(data):
    return assemble(data,allow_normalized_arithmetic=True,allow_sdk_sampler_model=True)[0]

def castle_walls(iso):
    """The golden barrier round the castle (native_barrier.castle): its programs against the source's stages with the
    clouds read through the maze, and its two images, the factors of that read, against it by the disc's own images."""
    import native_barrier
    from j3d_native_textures import source_images,stored_images
    rng=random.Random(117);number=lambda byte:F(2*byte-255,255)
    def bilinear(values,side,s,t):
        x,y=s*side-.5,t*side-.5;i,j=math.floor(x),math.floor(y);u,v=x-i,y-j
        a,b,c,d=i%side,(i+1)%side,(j%side)*side,((j+1)%side)*side
        return ((1-u)*values[c+a]+u*values[c+b])*(1-v)+((1-u)*values[d+a]+u*values[d+b])*v
    def grey(bti,across,size,first):
        side=int.from_bytes(bti[2:4],'big');at=int.from_bytes(bti[28:32],'big')
        return [bti[at+((y//4)*(side//across)+x//across)*32+((y%4)*across+x%across)*size+first] for y in range(side) for x in range(side)],side
    def colours(bti):
        """Its levels, each three lists of numbers in -1..1."""
        side=int.from_bytes(bti[2:4],'big');at=32;levels=[]
        assert bti[0]==6 and bti[2:4]==bti[4:6]
        for _ in range(bti[24]):
            texel=lambda x,y:at+((y//4)*(side//4)+x//4)*64+((y%4)*4+x%4)*2
            assert all(bti[texel(x,y)]==255 for y in range(side) for x in range(side))
            levels.append(([[bti[texel(x,y)+lane]*2/255-1 for y in range(side) for x in range(side)] for lane in (1,32,33)],side))
            at+=side*side*4;side//=2
        return levels
    programs_read=0
    for archive,file,count in [('/res/Object/Demo21_02.arc','demo21_ganonwall_cut00_gp_1.bmd',2),
            ('/res/Object/Y_gwall.arc','yganonwall.bmd',2),('/res/Object/V_CTGWall.arc','v_ctganonwall.bmd',5),
            ('/res/Object/Demo26_00.arc','demo26_gwall_cut00_gp_1.bmd',2)]:
        data=load(iso,archive,file);maze,clouds=native_barrier.castle(data)
        records,rows=programs(data);moved=[m for m in materials(data) if m.get('indirect_baked')]
        programs_read+=count;assert len(moved)==count and sum(bool(u.get('indirect_baked')) for u in plan(data)['uniforms'])>=1
        for source in moved:
            record,=[r for r in records if r['id']==source['id']];row,=[r for r in rows if r['id']==source['id']]
            assert len(record['stages'])<=6 and not row.get('passes')
            stage,=[s for s in source['stages'] if s.get('factor')];places={(i,s['coordinate']) for s in source['stages']
                if s['texture_slot']<8 for i in [source['textures'][s['texture_slot']]]}
            for n in range(120):
                source['konst'][2]=(*source['konst'][2][:3],rng.randrange(256)) # the fade, all that moves
                samples={at:[F(rng.randrange(256),255)]*4 for at in places}
                u,v=([rng.choice([0,255,rng.randrange(256)]) for _ in range(3)] for _ in range(2))
                read=min(F(1),max(F(0),sum(number(a)*number(b) for a,b in zip(u,v))))
                samples[clouds,stage['coordinate']]=[read]*4;expected=gx_eval(source,samples,[F(1)]*4)
                samples[clouds,stage['coordinate']]=[*(F(c,255) for c in u),F(1)];samples[stage['factor']]=[*(F(c,255) for c in v),F(1)]
                got=native_eval(wire(record,source),row['bindings'],samples,[F(1)]*4,True)
                assert max(abs(a-b) for a,b in zip(got,expected))<=F(3,255),(archive,source['id'],n,[float(v) for v in got],[float(v) for v in expected])
        old={i:b for i,b,_ in stored_images(data)};new={i:b for i,b,_ in source_images(data)}
        assert {i for i in old if old[i]!=new[i]}=={maze,clouds}
        dark,side=grey(old[maze],4,2,1);sky,wide=grey(old[clouds],8,1,0);v=colours(new[maze]);(u,across),=colours(new[clouds])
        assert [size for _,size in v]==[128,64,32,16,8] and across==wide
        result=[]
        for level,texels in ((0,.35),(0,1),(1,2),(2,4)): # what a pixel shows that covers so many texels of the maze
            wrong=lines=0;spots=400;factor,size=v[level]
            for _ in range(spots):
                left,top=rng.random(),rng.random();shown=[];fine=8
                for n in range(fine*fine):
                    s,t=left+(n%fine-3.5)/fine*texels/1280,top+(n//fine-3.5)/fine*texels/1280;i=bilinear(dark,side,10*s,10*t)
                    shown.append(bilinear(sky,wide,1.5*s+(128-i)/256,2.5*t+(i-128)/256))
                true=sum(shown)/len(shown);drawn=255*min(1,max(0,sum(bilinear(a,wide,1.5*left,2.5*top)*bilinear(b,size,10*left,10*top) for a,b in zip(u,factor))))
                without=bilinear(sky,wide,1.5*left+.5,2.5*top+.5) # the clouds black and white read
                wrong+=(drawn-true)**2/spots;lines+=(without-true)**2/spots
            result.append((wrong**.5,lines**.5))
        assert all(wrong<limit and lines>2.5*wrong for (wrong,lines),limit in zip(result,(19,14,16,17))),(archive,result)
    print('PASS the castle barrier: %d programs, its read within %s of 255 at 0.35, 1, 2 and 4 texels a pixel (%s without the lines)'%(programs_read,*(', '.join('%.0f'%r[k] for r in result) for k in (0,1))))

def test(iso):
    castle_walls(iso)
    for archive,file,index,kind in [
            ('/res/Object/@bg0019.arc','model0.bmd',1,'crest'),
            ('/res/Object/@bg0019.arc','model0.bmd',2,'crest'),
            ('/res/Stage/D_MN01B/R51_00.arc','model.bmd',11,'wave'),
            ('/res/Object/L3_bwater.arc','lv3boss_water.bmd',1,'wave')]:
        data=load(iso,archive,file)
        r,rows=programs(data)
        source=list(materials(data))[index]
        passes=[wire(m,source) for m in r if m['id']&65535==index+1]
        assert len(passes)==(2 if kind=='crest' else 7)
        assert all(not m['depth_write'] for m in passes)
        # Feed the compiled programs, including the delayed combiner buffer.
        # Sample within each band and on either side of each wrap.
        for x in range(256):
            a,b=(255,x) if kind=='crest' else (0,x)
            samples={(q['image'],q['coordinate']):[F(t,255)]*4 for q,t in zip(rows[index]['bindings'],(a,b),strict=True)}
            got=[]
            for prog in passes:
                alpha=round(native_eval(prog,rows[index]['bindings'],samples,[F(1)]*4,True)[3]*255)
                ref=prog['alpha_reference']
                if (alpha<=ref if prog['alpha']=='lessEqual' else alpha>=ref) and alpha:
                    got.append(alpha)
            assert len(got)<=1,(archive,x,got)
            expected=(191+x)%256 if kind=='crest' else (2*x)%256
            if expected>(100 if kind=='crest' else 50) and expected<240:expected=0
            assert abs(sum(got)-expected)<=2,(archive,x,got,expected)
    print('PASS Zora and Lakebed alpha windows')
    d=load(iso,'/res/Object/Kytag15.arc','ef_screen_sabaku.bmd')
    p=plan(d)
    assert p['uniforms'][0]['depth_snapshot'] and p['uniforms'][0]['scene_snapshot']
    p['uniforms'][0]['scene_snapshot']=False
    try:compile_plan(p)
    except ValueError:pass
    else:raise AssertionError('Depth without colour admitted')
    r,m=programs(d)
    orig=next(iter(materials(d)))
    for threshold in (100,160,180,255):
        orig['registers'][0]=(0,0,0,-threshold)
        program=wire(r[0],orig)
        for hi in (0,128,253,254,255):
            for mid in range(256):
                samples={(0,0):[F(1,2)]*4,(2,2):[F(0),F(255-hi,255),F(255-mid,255),F(1)]}
                alpha=native_eval(program,m[0]['bindings'],samples,[F(1)]*4,True)[3]
                expected=min(255,max(0,4*((mid if hi==255 else 0)-threshold)))
                assert alpha==F(expected,255),(hi,mid,threshold,alpha)
    print('PASS 5120 depth samples, including 0xfe/0xff boundary and animated opacity')
    for suffix in 'ab':
        d=load(iso,'/res/Object/Obj_gb.arc',f'ef_gndbarrier_{suffix}.bmd')
        u,=[v for v in plan(d)['uniforms'] if v['phase_atlas']]
        assert u['coordinates']==[2,3,0]
    d=load(iso,'/res/Object/Kmdl.arc','al.bmd')
    assert any(u.get('signed_mask',0)&2 for u in plan(d)['uniforms'])
    print('PASS both animated barrier banks and signed C1 on Link')
    def corner(x,y):
        return dict(position=[x,y,0],normal=[0,0,1],uv=[[x,y],[0,0],[0,0]],
                    color=[255]*4,bones=[0]*4,weights=[255,0,0,0])
    grid=dict(vertices=[corner(0,0),corner(1,0),corner(0,1),corner(1,1)],indices=[0,1,2,2,1,3])
    subdivide(grid,5)
    assert len(grid['vertices'])==1089 and len(grid['indices'])==6144
    for i in range(0,len(grid['indices']),3):
        a,b,c=[grid['vertices'][j]['uv'][0] for j in grid['indices'][i:i+3]]
        assert (b[0]-a[0])*(c[1]-a[1])-(c[0]-a[0])*(b[1]-a[1])==1/1024
    print('PASS shared edges, UV area and winding on 2048 triangles')
if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--iso',required=True,type=Path)
    test(ap.parse_args().iso)
