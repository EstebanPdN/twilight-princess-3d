#!/usr/bin/env python3
"""Offline generated world levels (j3d_native_world_mips.py) against the GX build's rules."""
import argparse
from pathlib import Path
import random
import struct
import j3d_native_textures as compiler
import j3d_native_world_mips as world

ROOT=Path(__file__).resolve().parents[2]


def sized(kind,width,height,*cells):
    """TEX1 model with one level per cell, each cell repeated (test_j3d_native_textures.model, any size)."""
    bw,bh,_=compiler.BLOCKS[kind]
    block=bytearray(64);block[:4]=b'TEX1';struct.pack_into('>H',block,8,1);struct.pack_into('>I',block,12,32)
    header=bytearray(32);header[0]=kind;struct.pack_into('>HH',header,2,width,height);header[24]=len(cells)
    struct.pack_into('>i',header,28,32);block[32:64]=header
    for n,cell in enumerate(cells):block.extend(cell*(((width>>n)//bw)*((height>>n)//bh)))
    block.extend(bytes((-len(block))%32));struct.pack_into('>I',block,4,len(block))
    blocks=[b'VTX1'+struct.pack('>I',8),b'SHP1'+struct.pack('>I',8),b'DRW1'+struct.pack('>I',8),b'JNT1'+struct.pack('>I',8),bytes(block)]
    return struct.pack('>8sII16x',b'J3D2bmd3',32+sum(map(len,blocks)),len(blocks))+b''.join(blocks)


def brute_threshold(compare):
    f0,r0,op,f1,r1=compare
    passing=[]
    for a in range(256):
        p0=bool(f0&(1 if a<r0 else 2 if a==r0 else 4));p1=bool(f1&(1 if a<r1 else 2 if a==r1 else 4))
        passing.append([p0 and p1,p0 or p1,p0!=p1,p0==p1][op])
    if not any(passing):return None
    first=passing.index(True)
    return first if all(passing[first:]) else None


def header(levels=1,minimum=1,max_lod=0,wrap=(1,1),size=(128,128),bias=0):
    h=bytearray(32);h[0]=14;struct.pack_into('>HH',h,2,*size);h[6],h[7]=wrap
    h[20]=minimum;h[21]=1;h[23]=max_lod;h[24]=levels;struct.pack_into('>h',h,26,bias);return bytes(h)


def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--output',type=Path,required=True);args=parser.parse_args()
    out=args.output.resolve();out.mkdir(parents=True,exist_ok=True)
    # 1. The alpha test as one threshold, against every passing set.
    rng=random.Random(7);count=0
    for _ in range(20000):
        compare=(rng.randrange(8),rng.choice([0,1,2,127,128,254,255,rng.randrange(256)]),rng.randrange(4),rng.randrange(8),rng.choice([0,1,128,255,rng.randrange(256)]))
        assert world.alpha_threshold(compare)==brute_threshold(compare),compare;count+=1
    # 2. Which images get levels: the first world bind decides; authored
    # chains only in rooms and only when the game reads all of them.
    one,chain,clamped=header(),header(3,5,16),header(3,5,8)
    use={'reference':0,'opaque_depth':True,'weight':False} # without a role: the alpha as stored
    binds=[(0,one,None),(0,one,dict(use,reference=128)),(0,one,use),(1,chain,use),(2,clamped,use),(3,one,None)]
    assert world.requests(binds,room=False)=={0:(128,1,None)}
    assert world.requests(binds,room=True)=={0:(128,1,None),1:(0,3,None)}
    # A blend that multiplies by the tested alpha: J3D's translucent preset
    # (alpha > 0) is no cutout; a real cutout keeps its light too, also when
    # an opaque material binds the image first.
    generator={'source_generator':(1,4,60)}
    state=lambda compare,blend:{'indirect':False,'alpha_compare':compare,'blend':blend,'opaque_depth':False}
    greater,blended,added,opaque,removed=(4,0,1,4,0),(1,4,5),(1,4,1),(0,4,5),(3,4,3)
    want={blended:True,added:True,(1,1,5):True,opaque:False,removed:False,(1,1,1):False}
    for blend,weight in want.items():
        got=world.binding_use(state(greater,blend),generator)
        assert got=={'reference':1,'opaque_depth':False,'weight':weight,'role':'texel'},(blend,got);count+=1
        assert world.requests([(0,one,got)],room=False)=={0:(0,1,None) if weight else (1,1,None)},blend
    cutout=lambda blend:world.binding_use(state((6,128,0,3,255),blend),generator)
    assert world.requests([(0,one,cutout(opaque))],room=True)=={0:(128,1,None)}
    assert world.requests([(0,one,cutout(opaque)),(0,one,cutout(blended))],room=True)=={0:(128,1,'weight')}
    assert world.requests([(0,one,world.binding_use(state((6,world.FILL_TEST+1,0,3,255),added),generator))],room=False)=={0:(world.FILL_TEST+1,1,'weight')}
    # An alpha that shows in bands: never a copy the game does not have, below a
    # chain of its own neither. Without the bands the same binding asks for them.
    banded=dict(state((3,90,1,6,240),added),bands=True);plain=dict(banded,bands=False)
    assert world.binding_use(banded,generator) is None and world.binding_use(plain,generator)=={'reference':None,'opaque_depth':False,'weight':True,'role':'texel'}
    assert world.requests([(0,chain,world.binding_use(banded,generator))],room=True)=={} and world.requests([(0,chain,world.binding_use(plain,generator))],room=True)=={0:(None,3,None)};count+=2
    # Detail of light on a layer that adds: the binding stays on the only level
    # the game has, and asks for no copies. Not for smooth light, other blends,
    # colour formats or an image larger than the texture cache (twice in an actor).
    image=lambda kind,size,cell:next(b for _,b,_ in compiler.source_images(sized(kind,*size,cell)))
    line4,line8,even,faint=b'\xff'*4+bytes(28),b'\xff'*8+bytes(24),b'\x77'*32,(b'\x80'*4+b'\x90'*4)*4
    for blend,kind,size,cell,room,fine in [(added,0,(64,64),line4,True,True),((1,1,1),0,(64,128),line4,False,True),(added,1,(64,64),line8,True,True),
                                           (added,2,(64,64),line8,False,True),(added,3,(64,64),line8,False,True),(added,0,(128,128),line4,True,True),
                                           (added,0,(256,128),line4,False,True),(added,0,(256,128),line4,True,False),(added,0,(256,256),line4,False,False),
                                           (added,0,(64,64),even,False,False),(added,1,(64,64),faint,False,False),(blended,0,(64,64),line4,False,False),
                                           (opaque,0,(64,64),line4,False,False),(added,4,(64,64),line8,False,False)]:
        got=world.binding_use(state((7,0,1,7,0),blend),generator,image(kind,size,cell),room)
        assert (got is None) is fine,(blend,kind,size,room,fine,got);count+=1
    # Thin lines of a model that is no room are read a level later; blends,
    # opaque draws and formats with an alpha of their own alike.
    halves,mild=(b'\xff\x00'*2+b'\x00\xff'*2)*4,(b'\x80'*8+b'\x8e'*8)*2
    for blend,kind,size,cell,room,sharp in [(opaque,0,(64,64),b'\xf0'*32,False,True),(opaque,0,(64,64),b'\xf0'*32,True,False),(blended,1,(64,64),halves,False,True),
                                            (opaque,2,(64,64),b'\xf0\x00'*16,False,True),(opaque,3,(64,64),(b'\x40\xff'+b'\x40\x00')*8,False,True),
                                            (opaque,0,(64,64),b'\xff\x00'*16,False,False),(opaque,1,(64,64),mild,False,False),(opaque,1,(64,64),even,False,False),
                                            (opaque,4,(64,64),b'\xff\xff\x00\x00'*8,False,False),(opaque,1,(24,12),halves,False,False),
                                            # A faint line on nothing, on nothing in a room, and on a bright ground.
                                            (opaque,0,(64,64),b'\x33'*4+bytes(28),False,True),(opaque,0,(64,64),b'\x33'*4+bytes(28),True,False),
                                            (opaque,0,(64,64),b'\xff'*4+b'\xcc'*28,False,False)]:
        got=world.binding_use(state((7,0,1,7,0),blend),generator,image(kind,size,cell),room)
        assert got.get('sharp',False) is sharp,(blend,kind,size,room,sharp,got);count+=1
    many=header(3,5,16)+bytes(64);assert not world.thin_lines(many,False) and not world.thin_lines(b'',False);count+=1
    (rows,)=world.first_level(image(0,(16,16),bytes(range(32))))
    assert rows[0][:8]==[0,0,0,17,0,34,0,51] and rows[1][:2]==[0,68] and rows[0][8:]==rows[0][:8] and rows[15]==rows[7];count+=1
    alpha,grey=world.first_level(image(2,(8,8),bytes(range(0x10,0x30))))
    assert alpha[0][:2]==[17,17] and grey[0][:3]==[0,17,34] and alpha[2][0]==34 and alpha[4]==alpha[0];count+=1
    alpha,grey=world.first_level(image(3,(8,8),bytes(range(32))))
    assert alpha[0][:2]==[0,2] and grey[0][:2]==[1,3] and alpha[1][0]==8 and grey[3][3]==31;count+=1
    # Which texels pass, in the four formats with an alpha of their own.
    word=lambda bits:struct.pack('>HHI',0,0xffff,bits) # first <= second: code 3 is nothing
    tile=lambda *codes:b''.join(map(word,codes))
    seen=world.passing(image(14,(8,8),tile(0xc0000000,0,0x00000003,0xffffffff)),128)
    assert seen[0]==[False]+[True]*7 and seen[7]==[True]*3+[False]*5 and seen[4]==[True]*4+[False]*4,seen
    seen=world.passing(image(14,(8,8),tile(0,0,3,0)),128);assert seen[7][3] is False and sum(map(sum,seen))==63
    assert world.passing(image(14,(8,8),struct.pack('>HHI',0xffff,0,0xffffffff)*4),128)==[[True]*8]*8 # four colours: never empty
    assert world.passing(image(2,(8,4),bytes([0x7f,0x80]*16)),128)==[[False,True]*4]*4
    assert world.passing(image(3,(4,4),bytes([127,255,128,0]*8)),128)==[[False,True]*2]*4
    assert world.passing(image(5,(4,4),b'\x80\x00\x3f\xff\x4f\xff\x7f\xff'*4),128)==[[True,False,True,True]]*4
    assert world.passing(image(4,(4,4),bytes(32)),128) is None;count+=6
    # A tree in the middle of a card that is larger than its image: the copies
    # would carry its top to the edge, and the clamp from there over the card.
    def tree(wrap,rows=(1,64),size=(64,64)): # IA8: opaque from the first to the last of rows, 16 texels of the middle
        w,h=size;pixels=bytearray(2*w*h)
        for y in range(*rows):
            for x in range(24,40):pixels[2*((y//4*(w//4)+x//4)*16+y%4*4+x%4)]=255
        b=bytearray(header(1,1,0,wrap,size));b[0]=3;struct.pack_into('>I',b,28,32);return bytes(b)+bytes(pixels)
    beyond,inside=(0,1,-.3,1),(0,1,0,1)
    def asked(reach):
        def give():asked.n+=1;return reach
        asked.n=0;return give
    for bti,reach,runs in [(tree((0,0)),beyond,True),(tree((1,0)),beyond,True),(tree((0,1)),beyond,False),(tree((1,1)),beyond,False),(tree((2,0)),(0,1,-.3,1),True),
                           (tree((0,0)),inside,False),(tree((0,0)),(0,1,-.02,1.02),False),(tree((0,0)),(-.4,1.4,0,1),False),(tree((0,0),(0,64)),beyond,False),
                           (tree((0,0),(8,56)),(-1,2,-1,2),False),(tree((0,0),(8,63)),(0,1,0,1.3),True),(tree((0,0),(8,63)),beyond,False)]:
        assert world.runs_on(bti,128,asked(reach)) is runs,(bti[6:8],reach,runs);count+=1
    assert not world.runs_on(tree((1,1)),128,asked(beyond)) and asked.n==0 # the model's shape is worked out only for an image that can do it
    assert not world.runs_on(tree((0,0)),None,asked(beyond)) and not world.runs_on(tree((0,0)),world.FILL_TEST,asked(beyond)) and not world.runs_on(header(wrap=(0,0)),128,asked(beyond))
    several=bytearray(tree((0,0)));several[24]=3;assert not world.runs_on(bytes(several),128,asked(beyond));count+=3
    cutting=state((6,128,0,3,255),opaque);reached=[]
    assert world.binding_use(cutting,generator,tree((0,0)),True,reach=lambda channel:reached.append(channel) or beyond) is None and reached==[0]
    assert world.binding_use(cutting,generator,tree((0,0)),True,reach=lambda channel:inside)==world.binding_use(cutting,generator,tree((0,0)),True);count+=2
    # 3. Samplers, as bindGxTexture sets them.
    native={'wrap_s':'repeat','wrap_t':'repeat','magnify':'linear','minify':'linear','mipmap':'nearest','first_level':0,'last_level':0,'lod_bias':0}
    s=world.sampler(native,one,5,use,generated_reference=0,room=False,stage=None)
    assert (s['mipmap'],s['first_level'],s['last_level'],s['lod_bias'])==('linear',0,4,-128),s
    assert world.sampler(native,one,5,dict(use,sharp=True),generated_reference=0,room=False,stage=None)==dict(s,lod_bias=-384) # thin lines: a level later
    assert world.sampler(native,one,1,dict(use,sharp=True),generated_reference=0,room=False,stage=None)==native # no copies: nothing to choose
    assert world.sampler(native,one,5,None,generated_reference=0,room=True,stage=None)==native # not a world bind: base level as authored
    cut=dict(use,reference=128,opaque_depth=False)
    assert world.sampler(native,one,5,cut,generated_reference=128,room=True,stage=None)['lod_bias']==128 # room cutout: one level earlier
    assert world.sampler(native,one,5,cut,generated_reference=128,room=False,stage=None)['lod_bias']==-128
    # The hill of the golden wolves reads its cutouts as the game has them, and nothing else.
    assert world.sampler(native,one,5,cut,generated_reference=128,room=True,stage='F_SP200')==native
    assert world.sampler(native,one,5,use,generated_reference=0,room=True,stage='F_SP200')==world.sampler(native,one,5,use,generated_reference=0,room=True,stage=None)
    assert world.sampler(native,one,5,use,generated_reference=0,room=True,stage='F_SP104')['lod_bias']==0 # spring terrain +0.5
    assert world.sampler(native,header(size=(64,64)),4,use,generated_reference=0,room=True,stage='F_SP104')['lod_bias']==-128 # under 128x128
    native3=dict(native,mipmap='linear',last_level=2,lod_bias=-40)
    s=world.sampler(native3,chain,5,use,generated_reference=0,room=True,stage=None)
    assert (s['mipmap'],s['last_level'],s['lod_bias'])==('linear',4,-40),s # authored chain: game bias kept, chain extended
    assert world.sampler(native3,chain,3,use,generated_reference=0,room=True,stage=None)==native3
    assert world.sampler(native3,chain,5,cut,generated_reference=128,room=True,stage='F_SP200')==world.sampler(native3,chain,5,cut,generated_reference=128,room=True,stage=None);count+=3
    # 4. The levels themselves come from the GX generator (runtime/texture_gx.cpp).
    decoder=out/'image-compiler';compiler.build_decoder(ROOT,decoder)
    # RGB565 64x64 checkerboard: each 4x4 cell alternates white and black texels.
    cell=b''.join(struct.pack('>H',0xffff if (x+y)%2 else 0) for y in range(4) for x in range(4))
    source=sized(4,64,64,cell)
    for request,levels in [(None,1),((None,1,None),4),((0,1,None),4),((0,1,'plain'),4),((None,1,'spread'),4)]:
        scratch=out/f'rgb565-{levels}-{request}';scratch.mkdir()
        packed,receipt=compiler.convert(source,decoder,scratch,world_levels=None if request is None else {0:request})
        row=receipt['images'][0];assert row['native_levels']==levels,row
        if levels>1:
            at=struct.unpack_from('<I',packed,52)[0];payload=packed[at:]
            tail=payload[64*64*2:64*64*2+(32*32+16*16+8*8)*2]
            # (255+255+0+0)/4 per channel in the generator's fixed point: R5 16, G6 32, B5 16.
            assert set(struct.unpack(f'<{len(tail)//2}H',tail))=={(16<<11)|(32<<5)|16},sorted(set(tail))[:4]
        count+=1
    # IA4 (multi-bit alpha): no levels without one alpha threshold, as GX.
    source=sized(2,64,64,b'\xa3'*32)
    for request,levels in [((None,1,None),1),((0,1,None),4),((50,1,'weight'),4),((None,1,'spread'),4),((0,1,'plain'),4)]:
        scratch=out/f'ia4-{request[0]}-{request[2]}';scratch.mkdir()
        _,receipt=compiler.convert(source,decoder,scratch,world_levels={0:request})
        assert receipt['images'][0]['native_levels']==levels,receipt['images'][0];count+=1
    # 5. Levels an artist drew, by the Mac renderer's test: a mean difference
    # above 15 % of 256 against the BASE halved again and again.
    i8=lambda *v:(1,[bytes([x])*32 for x in v])                      # intensity is also its alpha
    ia8=lambda *v:(3,[bytes((a,i))*16 for i,a in v])
    rgb=lambda *v:(4,[struct.pack('>H',(x<<11)|(2*x<<5)|x)*16 for x in v])
    checker=(4,[cell]+[b'\x84\x10'*16]*3)                            # the right halving of a checkerboard
    drawn=[(i8(100,138,138,138),False),(i8(100,139,139,139),True),   # 14.8 and 15.2; from the level above only 5
           (i8(100,100,100,180),False),(i8(100,100,180,180),True),   # 10.4 and 20.8: the mean over the levels
           (ia8((90,0),(90,76)),False),(ia8((90,0),(90,78)),True),   # one channel of four: the beam of the Sacred Grove
           (rgb(0,5),False),(rgb(0,6),True),(checker,False),(i8(0),False)]
    for n,((kind,cells),want) in enumerate(drawn):
        scratch=out/f'drawn-{n}';scratch.mkdir()
        _,receipt=compiler.convert(sized(kind,64,64,*cells),decoder,scratch)
        row=receipt['images'][0];assert row.get('drawn_levels',False) is want,(n,row);count+=1
    # Of those, the ones whose first level shows nothing and a later one does.
    empty=[(ia8((90,0),(90,120),(90,121),(90,0)),True),              # the light beams
           (i8(0,255),True),(ia8((90,1),(90,120),(90,121),(90,0)),False),
           (ia8((90,255),(90,135),(90,0)),False),                    # water and walls that end far away
           (ia8((0,0),(200,0)),False),(rgb(0,31),False)]             # never there; no alpha to look at
    for n,((kind,cells),want) in enumerate(empty):
        scratch=out/f'empty-{n}';scratch.mkdir()
        _,receipt=compiler.convert(sized(kind,64,64,*cells),decoder,scratch)
        row=receipt['images'][0];assert row['drawn_levels'] and row.get('empty_first_level',False) is want,(n,row);count+=1
    # The same picture with its levels in another place of the tile order: only
    # the arrangement differs, so the test must read the tiles as pictures.
    left=b''.join(bytes([255 if x<4 else 0]) for y in range(4) for x in range(8)) # I8 cell 8x4: left half white
    halves=[left,b''.join(bytes([255 if x%4<2 else 0]) for y in range(4) for x in range(8))] # its halving: 2 white, 2 black
    for cells,want in [(halves,False),([left,bytes(255-c for c in halves[1])],True)]:
        scratch=out/f'drawn-order-{want}';scratch.mkdir()
        _,receipt=compiler.convert(sized(1,64,64,*cells),decoder,scratch)
        assert receipt['images'][0].get('drawn_levels',False) is want,want;count+=1
    # Levels generated for a world image are never "drawn": only authored ones count.
    scratch=out/'drawn-generated';scratch.mkdir()
    _,receipt=compiler.convert(sized(4,64,64,cell),decoder,scratch,world_levels={0:(None,1,None)})
    assert receipt['images'][0]['native_levels']==4 and 'drawn_levels' not in receipt['images'][0];count+=1
    # The correction: 240 lines instead of 448, in the PICA's 1/256 of a level.
    for bias,want in [(0,-231),(128,-103),(-4000,-4096)]:
        assert world.drawn_sampler(dict(native,lod_bias=bias))==dict(native,lod_bias=want),bias;count+=1
    # Two levels for an empty first one, where the game's filter blends two.
    from native_model_plan import sampler_bytes
    beam=world.drawn_sampler(native3,True);assert beam==dict(native3,mipmap='blended',lod_bias=-271),beam;count+=1
    assert world.drawn_sampler(native3)['mipmap']=='linear' and world.drawn_sampler(native,True)['mipmap']=='nearest';count+=1
    assert world.sampler(beam,chain,3,use,generated_reference=0,room=True,stage=None)==beam;count+=1
    assert [sampler_bytes(s)[4] for s in (native,native3,beam)]==[0,1,2];count+=1
    for field in ('magnify','minify'):
        try:sampler_bytes(dict(native,**{field:'blended'}))
        except ValueError:count+=1
        else:raise AssertionError(field)
    from j3d_native_model import assemble
    from test_native_model_plan import fixture
    options=dict(allow_normalized_arithmetic=True,allow_sdk_sampler_model=True)
    plain,_,_=assemble(fixture(),**options);moved,_,_=assemble(fixture(),drawn={1:False},**options)
    biases=lambda plan:[[s.get('lod_bias') for s in p['samplers']] for p in plan['parts']]
    was,now=biases(plain),biases(moved)
    assert was!=now and all(b in (a,None if a is None else a-231) for x,y in zip(was,now) for a,b in zip(x,y)),(was,now)
    assert was[0][1]==-152 and now[0][1]==-383 and was[0][0]==now[0][0],(was,now);count+=1
    beams,_,_=assemble(fixture(),drawn={1:True},**options)
    for a,b in zip(moved['parts'],beams['parts']):
        for s,t in zip(a['samplers'],b['samplers']):
            assert t==(dict(s,mipmap='blended') if s.get('mipmap')=='linear' and s['lod_bias']==-383 else s),(s,t)
    assert any(s.get('mipmap')=='blended' for p in beams['parts'] for s in p['samplers']);count+=1
    print(f'PASS {count} world mip checks: alpha thresholds, first-bind requests, GX bind samplers, generated levels, drawn levels')


if __name__=='__main__':
    main()
