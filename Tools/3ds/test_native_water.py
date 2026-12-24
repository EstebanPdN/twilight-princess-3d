#!/usr/bin/env python3
"""Check packed water tracks and the compiled shader source against direct samples."""
import argparse
from hashlib import sha256
import json
import math
from pathlib import Path
import random
import struct
from j3d_native_geometry import sections, u16, u32
from list_stage_spawns import read_fst, rarc_files, yaz0
from test_native_shader import execute
from test_native_projective_shader import inputs

ROOT = Path(__file__).resolve().parents[2]


def check(iso, banks):
    with iso.open('rb') as file:
        pos, size = read_fst(file)['/res/Stage/F_SP102/R00_00.arc']
        file.seek(pos)
        archive = dict(rarc_files(yaz0(file.read(size))))
    raw = archive['model.bmd']
    assert u16(archive['model.btk'],42)==900
    tex = sections(raw)['TEX1']
    hdr = u32(tex,12)+9*32
    assert tex[hdr]==0 and u16(tex,hdr+2)==128 and u16(tex,hdr+4)==128
    base = hdr + u32(tex,hdr+28)
    def sample(x,y):
        a,b = x%128,y%128
        byte = tex[base+32*(16*(b//8)+a//8)+4*(b%8)+(a%8)//2]
        return 17*((byte>>4) if a%2==0 else (byte&15))

    data = (banks/(sha256(raw).hexdigest()+'.dna')).read_bytes()
    off = struct.unpack_from('<I',data,56)[0]
    assert data[off:off+8]==b'DUSKPN01'
    assert struct.unpack_from('<I',data,off+8)[0]==2
    entries = [struct.unpack_from('<8I',data,off+32+i*32)
               for i in range(struct.unpack_from('<I',data,off+16)[0])]
    water, = [r for r in entries if r[2]>>16]
    _,nv,field,vo,io,_,ib,_=water
    assert nv==212 and field>>16==1
    track=off+((io+ib+15)&~15)
    stride=(nv*4+15)&~15
    theta=math.pi*(32766//8)/4096
    c,s=math.cos(theta),math.sin(theta)
    errors=[]
    for i in range(nv):
        u,v=struct.unpack_from('<ff',data,off+vo+i*60+24)
        x=128*(.5+c*(u-.5)-s*(v-.5))-.5
        y=128*(.5+s*(u-.5)+c*(v-.5))-.5
        for frame in range(900):
            t=frame/900
            phase=1024*t
            k=int(phase)
            weight,lo,hi,bias=data[track+k*stride+4*i:track+k*stride+4*i+4]
            assert (weight,bias)==(255,128)
            value=lo+(hi-lo)*(phase-k)
            px,py=x+128*t,y+128*t
            ix,iy=math.floor(px),math.floor(py)
            dx,dy=px-ix,py-iy
            target=sum(sample(ix+a,iy+b)*(dx if a else 1-dx)*(dy if b else 1-dy)
                       for a in range(2) for b in range(2))
            errors.append(abs(value-target)*20/1024)
    errors.sort()
    assert errors[-1]<.25,errors[-1]

    src=(ROOT/'Source/platforms/3ds/native/scene_rigid_projective.v.pica').read_text()
    rng=random.Random(44)
    for case,(v,u,_,_) in enumerate(inputs(),1):
        # Rows 82-94 (extra point lights, u94 fog/warp controls) stay zero,
        # as test_native_projective_shader.inputs callers set them.
        u.extend([[0.]*4 for _ in range(11)]+[[-1.]*4]+[[0.]*4 for _ in range(13)])
        u[52][3]=0.
        u[67]=[0.,0.,0.,0.]
        u[63]=[0.]*4
        w=rng.random()
        v[7]=[255.,float(rng.randrange(256)),float(rng.randrange(256)),128.]
        u[53]=[1-w,w,-1.,0.]
        u[54]=[20/(1024*128),10/(1024*128),0.,0.]
        if case%2:u[81]=[.25,.5,.75,0.]
        result=execute(src,v,u)
        delta=(1-w)*v[7][1]+w*v[7][2]-128
        for unit in (0,1):
            for axis in (0,1):
                assert abs(result['outtex'+str(unit)][axis]-(v[2+unit][axis]+u[54][axis]*delta))<1.e-6
        if case%2:assert result['outcolor']==u[81]
    return dict(vertex_times=len(errors),mean_texel_error=sum(errors)/len(errors),
                max_texel_error=errors[-1],p95_texel_error=errors[int(.95*len(errors))],
                rigid_shader_cases=case,track_bytes=stride*1024,
                scope='Host model of diagonal scroll and shader math. No GPU pixel or timing measurements.')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--iso',required=True,type=Path)
    p.add_argument('--banks',required=True,type=Path)
    args=p.parse_args()
    print(json.dumps(check(args.iso,args.banks),indent=2))
