#!/usr/bin/env python3
"""Offline native ETC admission and exact-alpha regression checks."""
import argparse
import hashlib
import json
from pathlib import Path
import random
import native_texture_pack as pack
import native_texture_compression as compression
import texture_lab_formats as lab

ROOT=Path(__file__).resolve().parents[2]

def check_encoder(encoder,scratch):
    """The program tiles, encodes and judges by itself; the lab does the same
    with other code, one level after another, and the codec's own block packer."""
    noise=random.Random(1);images=[];sources=[]
    for fmt in ('rgb565','etc1','etc1a4','rgba8'):
        levels,rgbas=[],[]
        for w,h in ((32,16),(16,8)):
            if fmt=='rgb565':
                levels.append(noise.randbytes(w*h*2));rgbas.append(lab.decode16(levels[-1],w,h,'RGB565'))
            else:
                alphas={'etc1':(255,),'etc1a4':range(0,256,17),'rgba8':range(256)}[fmt]
                rgbas.append(b''.join(noise.randbytes(3)+bytes((noise.choice(alphas),)) for _ in range(w*h)));levels.append(pack.tile_rgba8(rgbas[-1],w,h))
        images.append({'id':len(images),'width':32,'height':16,'format':'rgb565' if fmt=='rgb565' else 'rgba8','levels':levels});sources.append((fmt,rgbas))
    # Pictures: slow changes, and blocks or halves of blocks of one colour, up to the ends of a channel.
    for spread in (1,2,4,9,20,60,140):
        w,h=128,128;flat=[[noise.randrange(-40,296) for _ in range(3)] for _ in range(w*h//8)];rgba=bytearray()
        for y in range(h):
            for x in range(w):
                block=y//4*(w//4)+x//4;half=(x%4>=2) if block%2 else (y%4>=2)
                grain=0 if block%5<1 or block%5==1 and half else noise.randint(-spread,spread)
                base=flat[2*block+(half and block%3==0)];grey=block%7>2
                rgba+=bytes(max(0,min(255,c+(grain if grey else grain and noise.randint(-spread,spread)))) for c in base)+b'\xff'
        rgbas=[bytes(rgba)];images.append({'id':len(images),'width':w,'height':h,'format':'rgba8','levels':[pack.tile_rgba8(rgbas[0],w,h)]});sources.append(('etc1',rgbas))
    for image,(fmt,rgbas),result in zip(images,sources,compression.encode(images,encoder,scratch),strict=True):
        if fmt=='rgba8':assert result is None;continue
        native,levels,metrics=result;assert native==('etc1a4' if fmt=='etc1a4' else 'etc1')
        for n,rgba in enumerate(rgbas):
            w,h=image['width']>>n,image['height']>>n
            expected,_=lab.encode_etc(rgba,w,h,native.upper(),encoder,scratch);decoded=lab.decode_etc(expected,w,h,native.upper())
            errors=[a-b for i,(a,b) in enumerate(zip(rgba,decoded)) if i%4!=3]
            assert levels[n]==expected and decoded[3::4]==rgba[3::4]
            assert metrics[n]=={'max_rgb_error':max(map(abs,errors)),'rgb_mse':sum(e*e for e in errors)/len(errors),'alpha_exact':True}

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--codec-source',type=Path,required=True);parser.add_argument('--output',type=Path,required=True);args=parser.parse_args()
    out=args.output.resolve();out.mkdir(parents=True,exist_ok=True);encoder=out/'encoder';compression.build_encoder(ROOT,args.codec_source.resolve(),encoder)
    images=[]
    for identifier,alpha in [(1,255),(2,0),(3,128)]:
        levels=[]
        for width in (16,8):
            rgba=bytes(c for y in range(width) for x in range(width) for c in (100,120,140,255 if identifier==2 and (3*x+y)%5 else alpha))
            levels.append(pack.tile_rgba8(rgba,width,width))
        images.append({'id':identifier,'width':16,'height':16,'format':'rgba8','levels':levels})
    original=pack.compile_images(images);digest=hashlib.sha256(original).hexdigest()
    assert pack.compile_images(compression.images_from_pack(original))==original
    same,receipt=compression.compile_profile(original,out/'missing-codec',out,set(),digest)
    assert same==original and not receipt['default_enabled'] and receipt['encoder_sha256'] is None
    scratch=out/'lab';scratch.mkdir(exist_ok=False);check_encoder(encoder,scratch)
    scratch=out/'admitted';scratch.mkdir(exist_ok=False)
    converted,receipt=compression.compile_profile(original,encoder,scratch,{1,2,3},digest)
    result=compression.images_from_pack(converted)
    assert [r['format'] for r in result]==['etc1','etc1a4','rgba8']
    assert receipt['images'][2]['status']=='retained_alpha_precision' and result[2]==images[2]
    assert sum(map(len,result[0]['levels']))*8==sum(map(len,images[0]['levels']))
    assert sum(map(len,result[1]['levels']))*4==sum(map(len,images[1]['levels']))
    # Direct PICA block and alpha-nibble addresses, independently enumerated
    # rather than only trusting encoder/decoder mutual agreement.
    for bx,by in [(0,0),(4,0),(0,4),(4,4),(8,0),(0,8),(12,12)]:
        block=((by//8)*2+bx//8)*4+((by%8)//4)*2+(bx%8)//4
        word=int.from_bytes(result[1]['levels'][0][block*16:block*16+8],'little')
        expected=sum((15 if (3*(bx+x)+by+y)%5 else 0)<<(4*(x*4+y)) for y in range(4) for x in range(4))
        assert word==expected
    assert not receipt['rendering_ready'] and not receipt['material_roles_validated']
    # A color tuple with channel differences1 cannot be exactly represented by
    # ETC1's quantized base channels plus one shared modifier.
    poor=pack.compile_images([{'id':1,'width':8,'height':8,'format':'rgba8','levels':[pack.tile_rgba8(bytes((1,2,3,255))*64,8,8)]}])
    scratch=out/'strict';scratch.mkdir(exist_ok=False)
    retained,strict=compression.compile_profile(poor,encoder,scratch,{1},hashlib.sha256(poor).hexdigest(),max_rgb_error=0,max_rgb_mse=0)
    assert retained==poor and strict['images'][0]['status']=='retained_rgb_quality'
    for name,limit,mse in [('maximum',0,65535),('mean-square',255,0)]:
        scratch=out/name;scratch.mkdir(exist_ok=False)
        retained,_=compression.compile_profile(poor,encoder,scratch,{1},hashlib.sha256(poor).hexdigest(),max_rgb_error=limit,max_rgb_mse=mse)
        assert retained==poor
    refused=0
    for ids,expected,limit in [({1},'bad',24),({4},digest,24),({True},digest,24),({1},digest,-1)]:
        try:compression.compile_profile(original,encoder,out,ids,expected,max_rgb_error=limit)
        except ValueError:refused+=1
        else:raise AssertionError('Invalid image policy accepted')
    for n in range(len(original)):
        try:compression.images_from_pack(original[:n])
        except ValueError:refused+=1
        else:raise AssertionError('Truncated native bank accepted')
    files=[ROOT/'Tools/3ds'/name for name in ['native_texture_compression.py','native_texture_pack.py','texture_lab_formats.py','texture_lab_etc_host.cpp','test_native_texture_compression.py']]
    (out/'receipt.json').write_text(json.dumps({'status':'pass','refusals':refused,'compression_receipt':receipt,'strict_quality_receipt':strict,
        'source_sha256':{str(p.relative_to(ROOT)):hashlib.sha256(p.read_bytes()).hexdigest() for p in files},'scope':'Stored bytes and admission only; not GPU, sampler or material acceptance.'},indent=2)+'\n')
    print(f'PASS default OFF, encoder as the texture lab, bank-bound admission, ETC1/ETC1A4 exact alpha, quality rejection and {refused} invalid inputs')

if __name__=='__main__':main()
