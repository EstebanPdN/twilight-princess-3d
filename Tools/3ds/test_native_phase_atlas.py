#!/usr/bin/env python3
"""Compare the packed L8 animation to a host reference, without GPU timing."""
import argparse
import json
from math import floor
from pathlib import Path
import random
import struct
from j3d_native_textures import source_images
from list_stage_spawns import read_fst, rarc_files, yaz0
from native_phase_atlas import SUN_SHA, sun_source


def filter4(sample, x, y):
    i, j = floor(x), floor(y)
    a, b = x-i, y-j
    return ((1-a)*(1-b)*sample(i,j)+a*(1-b)*sample(i+1,j)
            +(1-a)*b*sample(i,j+1)+a*b*sample(i+1,j+1))


def decode(buf, wrap):
    out = [[0]*64 for _ in range(64)]
    for index, value in enumerate(buf[32:]):
        block, inner = divmod(index, 32)
        x = block%8*8 + inner%4*2
        y = block//8*8 + inner//4
        out[y][x:x+2] = [17*(value>>4),17*(value&15)]
    def sample(x,y):
        if wrap:
            return out[y%64][x%64]
        return out[max(0,min(63,y))][max(0,min(63,x))]
    return sample


def check(iso,banks):
    with iso.open('rb') as stream:
        pos,n=read_fst(stream)['/res/Stage/F_SP122/STG_00.arc']
        stream.seek(pos)
        arc=dict(rarc_files(yaz0(stream.read(n))))
    data=arc['vrbox_sun.bmd']
    assert sun_source(data) and not sun_source(data[:-1]+bytes([data[-1]^1]))
    assert struct.unpack_from('>H',arc['vrbox_sun.btk'],42)[0]==240
    images=list(source_images(data))
    mask,noise=decode(images[0][1],False),decode(images[1][1],True)
    bank=(banks/(SUN_SHA+'.dna')).read_bytes()
    off=struct.unpack_from('<I',bank,64)[0]
    assert bank[off:off+8]==b'DUSKTX01'
    index,w,h,kind,levels,start,size,_=struct.unpack_from('<8I',bank,off+64)
    assert (index,w,h,kind,levels,size)==(2,1024,1024,5,1,1<<20)
    pixels=bank[off+start:off+start+size]
    assert len(pixels)==size
    def read(x,y):
        y=1023-y
        morton=(x&1)+2*(y&1)+2*(x&2)+4*(y&2)+4*(x&4)+8*(y&4)
        return pixels[(y//8*128+x//8)*64+morton]
    def reference(u,v,t):
        # Original port's bilinear repeated I4 sample and scaled matrix,
        # followed by a clamped bilinear I4 sample.
        z=filter4(noise,(.5+(u-.5)*.1)*64-.5,(.5+(v-.5)*3+t)*64-.5)-128
        return filter4(mask,u*64-.5+z*int(.1*1024)/1024/16,
                       v*64-.5+z*int(.45*1024)/1024/16)
    rng=random.Random(241)
    errors=[]
    for frame in range(240):
        cell=((frame*64+120)//240)%64
        for _ in range(256):
            u,v=rng.random(),rng.random()
            x=128*(cell%8)+32+64*u-.5
            y=128*(cell//8)+32+64*v-.5
            errors.append(abs(filter4(read,x,y)-reference(u,v,frame/240)))
    for phase in range(64):
        for _ in range(128):
            x,y=rng.randrange(-28,92),rng.randrange(-28,92)
            exact=reference((x+.5)/64,(y+.5)/64,phase/64)
            actual=read(128*(phase%8)+32+x,128*(phase//8)+32+y)
            assert abs(actual-exact)<=.500001
    errors.sort()
    return dict(scope='Host mask samples in 0..255, before blending. No hardware measurement.',
                samples=len(errors),frames=240,centers=64*128,mean=sum(errors)/len(errors),
                p95=errors[int(len(errors)*.95)],maximum=errors[-1],texture_bytes=size)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--iso',type=Path,required=True)
    parser.add_argument('--banks',type=Path,required=True)
    args=parser.parse_args()
    print(json.dumps(check(args.iso,args.banks),indent=2))
