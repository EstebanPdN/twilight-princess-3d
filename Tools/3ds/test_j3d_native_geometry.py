#!/usr/bin/env python3
"""Independent binary fixtures for the Mac-only J3D native geometry compiler."""
import argparse
import copy
import hashlib
import json
from pathlib import Path
import struct
import j3d_native_geometry as convert
import native_mesh_pack as pack

ROOT=Path(__file__).resolve().parents[2]

def word(data,at,value):struct.pack_into('>I',data,at,value)
def half(data,at,value):struct.pack_into('>H',data,at,value)
def append(block,alignment,payload):
    block.extend(bytes((-len(block))%alignment));offset=len(block);block.extend(payload);return offset
def finish(block,kind):
    block.extend(bytes((-len(block))%32));block[:4]=kind;word(block,4,len(block));return bytes(block)

def model(primitive=0x98,groups=2,color_type=0,normal_count=0,shape_mode=3):
    # Source fields are serialized independently from the converter, following
    # J3DVertexBlock/J3DShapeInitData/J3DShapeMtxInitData in the original headers.
    v=bytearray(64)
    formats=[(9,1,3,2),(10,normal_count,1,0),(11,int(color_type>=3),color_type,0),(13,1,3,8),(14,1,4,0)]
    raw=b''.join(struct.pack('>IIIB3x',*f) for f in formats)+struct.pack('>I12x',255)
    word(v,8,append(v,16,raw))
    positions=[(-8,0,0),(8,0,0),(8,8,0),(-8,8,0)]
    word(v,12,append(v,16,b''.join(struct.pack('>3h',*p) for p in positions)))
    word(v,16,append(v,16,bytes([0,0,64])))
    colors=[0xf800,0x07e0,0x001f,0xffff]
    color_payload=b''.join(struct.pack('>H',c) for c in colors) if color_type in (0,3) else bytes([255,0,0,255]*4)
    word(v,24,append(v,16,color_payload))
    uv=[(-128,0),(256,0),(256,320),(-128,320)]
    word(v,32,append(v,16,b''.join(struct.pack('>2h',*p) for p in uv)))
    v=finish(v,b'VTX1')
    d=bytearray(20);half(d,8,3);word(d,12,append(d,4,bytes(3)));word(d,16,append(d,4,struct.pack('>3H',0,1,2)));d=finish(d,b'DRW1')
    j=bytearray(24);half(j,8,3);j=finish(j,b'JNT1')
    s=bytearray(44);half(s,8,1)
    init=bytearray(40);init[0]=shape_mode;half(init,2,groups)
    word(s,12,append(s,4,init));word(s,16,append(s,2,struct.pack('>H',0)))
    desc=[(0,1),(9,3),(10,2),(11,2),(13,3),(14,1)]
    word(s,24,append(s,4,b''.join(struct.pack('>II',*item) for item in reversed(desc))+struct.pack('>II',255,0)))
    word(s,28,append(s,2,struct.pack('>4H',0,1,65535,2)))
    display=bytearray();draws=[]
    for group in range(groups):
        start=len(display);display.extend(struct.pack('>BH',primitive,4 if primitive!=0x90 else 3))
        for i in range(4 if primitive!=0x90 else 3):
            selector=3 if i in (1,2) else 0
            display.extend(struct.pack('>BHBBH2f',selector,i,0,i,i,float(i)+.25,float(group)+.5))
        display.extend(bytes((-len(display))%32));draws.append((len(display)-start,start))
    word(s,32,append(s,32,display))
    word(s,36,append(s,4,b''.join(struct.pack('>HHI',0,2,2*g) for g in range(groups))))
    word(s,40,append(s,4,b''.join(struct.pack('>II',*draw) for draw in draws)));s=finish(s,b'SHP1')
    blocks=[v,d,j,s];header=bytearray(32);header[:8]=b'J3D2bmd3';word(header,8,32+sum(map(len,blocks)));word(header,12,len(blocks))
    return bytes(header)+b''.join(blocks)

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--output',type=Path,required=True);args=parser.parse_args();out=args.output.resolve();out.mkdir(parents=True,exist_ok=True)
    source=model();document,native,metadata=convert.convert(source)
    assert metadata['geometry_attribute_streams_complete'] and not metadata['rendering_ready'] and not metadata['materials_converted'] and not metadata['animations_converted']
    # Two source groups of one shape: one piece of their three matrices, or two
    # pieces where they do not fit. The second group inherits matrix 0.
    assert [(m['draw_matrix_palette'],m['source_group'],m['palette_batch']) for m in metadata['meshes']]==[([0,1,2],0,0)]
    assert document['meshes'][0]['indices']==[0,1,2,2,1,3,4,5,6,6,5,7]
    room=convert.PALETTE;convert.PALETTE=2;convert.shaped.cache_clear();convert.finished.cache_clear()
    try:apart,_,cut=convert.convert(source)
    finally:convert.PALETTE=room;convert.shaped.cache_clear();convert.finished.cache_clear()
    assert [(m['draw_matrix_palette'],m['source_group'],m['palette_batch']) for m in cut['meshes']]==[([0,1],0,0),([0,2],1,1)]
    assert [m['indices'] for m in apart['meshes']]==[[0,1,2,2,1,3]]*2
    for vertices,bone in [(document['meshes'][0]['vertices'],[1,2]),(apart['meshes'][0]['vertices']+apart['meshes'][1]['vertices'],[1,1])]:
        assert len(vertices)==8
        for group in range(2):
            v=vertices[4*group:]
            assert v[0]['position']==[-2,0,0]
            assert v[0]['normal']==[0,0,1]
            assert v[0]['uv'][0]==[-.5,0]
            assert v[0]['uv'][1]==[.25,group+.5]
            assert v[0]['color']==[255,0,0,255]
            assert v[0]['bones']==[0,0,0,0] and v[1]['bones']==[bone[group],0,0,0]
    assert native==pack.compile_pack(document) and native==convert.convert(source)[1]
    assert convert.topology(0x80,4)==[(0,1,2),(2,3,0)]
    assert convert.topology(0xa0,4)==[(0,1,2),(0,2,3)]
    # All supported numeric/color paths have independently expected bytes.
    arrays=convert.Arrays(convert.sections(source)['VTX1'])
    for kind,raw,want in [(0,b'\xf8\x00',[255,0,0,255]),(0,b'\xa5\x14',[165,162,165,255]),(1,b'\x11\x22\x33',[17,34,51,255]),(2,b'\x11\x22\x33\x00',[17,34,51,255]),
                          (3,b'\xf1\x08',[255,17,0,136]),(4,b'\xff\x00\x00',[255,195,0,0]),(5,b'\x11\x22\x33\x44',[17,34,51,68])]:
        arrays.formats[11]=(int(kind>=3),kind,0);assert arrays.decode(11,raw)==want,(kind,arrays.decode(11,raw),want)
    # The pieces of a shape: every corner with its own matrix in the source
    # order, whatever the groups and the room; as few pieces as that order
    # allows; what two pieces share stays in place.
    import random
    rng=random.Random(47);shared=joined=kept=repeated=0
    for case in range(400):
        limit=rng.choice((2,3,8,16)) if case%4 else 16;ids=rng.sample(range(1024),rng.randint(1,40));groups=[]
        for group in range(rng.randint(1,9)):
            palette=rng.sample(ids,min(len(ids),rng.randint(1,10)))
            verts=[dict(position=[rng.randrange(4),0,-0.],normal=[0,0,1],uv=[[0,0]]*3,color=[255]*4,bones=[rng.randrange(len(palette)),0,0,0],weights=[255,0,0,0],
                        **({'source':(rng.randrange(3),)} if case%3==0 else {})) for _ in range(rng.randint(1,30))]
            corners=[rng.randrange(len(verts)) for _ in range(3*rng.randint(1,40))]
            # Two matrices of room cannot hold a triangle of three.
            if limit==2:corners=[c for t in range(0,len(corners),3) for c in (corners[t],corners[t+1],corners[t])]
            groups.append((group,verts,corners,palette))
        plain=lambda v:(v['position'],v.get('source'),str(v['position']))
        want=[(g,plain(v[i]),p[v[i]['bones'][0]]) for g,v,ix,p in groups for i in ix]
        before=copy.deepcopy(groups);pieces=list(convert.palette_batches(groups,limit));assert groups==before
        at=0
        for n,(group,verts,ix,palette) in enumerate(pieces):
            assert len(ix)%3==0 and len(set(palette))==len(palette)<=limit
            assert group==want[at][0]
            assert [(plain(verts[i]),palette[verts[i]['bones'][0]]) for i in ix]==[w[1:] for w in want[at:at+len(ix)]]
            at+=len(ix)
            if len(pieces)==len(groups)==1 and palette is groups[0][3]:continue # A shape of one group that fits: as it was.
            assert set(ix)==set(range(len(verts))) and {v['bones'][0] for v in verts}==set(range(len(palette)))
            assert len({(plain(v)[1:],v['bones'][0]) for v in verts})==len(verts);shared+=sum(len(g[1]) for g in groups)>sum(len(p[1]) for p in pieces)
            if n:
                last=pieces[n-1][3]
                assert len(set(last)|{w[2] for w in want[at-len(ix):at-len(ix)+3]})>limit # It could not go on.
                both=[m for m in palette if m in last];repeated+=len(both);kept+=sum(palette.index(m)==last.index(m) for m in both)
                assert all(palette.index(m)==last.index(m) for m in both if last.index(m)<len(palette))
        assert at==len(want);joined+=len(pieces)<len(groups)
    assert shared>500 and joined>100 and kept>.8*repeated>500,(shared,joined,kept,repeated)
    # One oversized batch splits into bounded chunks in triangle order, with
    # every vertex and its matrix slot unchanged.
    for limit_v,limit_i in ((7,9),(5,30),(90,12)):
        verts=[dict(id=i,bones=[i%4,0,0,0],weights=[255,0,0,0]) for i in range(90)]
        order=[x for t in range(200) for x in rng.sample(range(90),3)]
        chunks=list(convert.bounded_batches(verts,order,[3,5,7,9],limit_v,limit_i))
        assert len(chunks)>1 and all(len(v)<=limit_v and len(ix)<=limit_i and len(ix)%3==0 and bones==[3,5,7,9] for v,ix,bones in chunks)
        assert [(v[i]['id'],v[i]['bones'][0]) for v,ix,_ in chunks for i in ix]==[(i,i%4) for i in order]
    assert list(convert.bounded_batches(verts,order[:9],[3]))==[(verts,order[:9],[3])]
    # TEX3..TEX7 parse (and are dropped by packets); NBT normals stay refused.
    arrays.formats[16]=(1,3,8);arrays.formats[20]=(0,4,0);arrays.formats[12]=(0,3,0)
    assert arrays.layout(16)==4 and arrays.layout(20)==4 and arrays.decode(16,b'\x01\x00\xff\x00')==[1.,-1.]
    try:arrays.layout(12)
    except convert.Unsupported:pass
    else:raise AssertionError('Attribute 12 accepted')
    refused=0
    for i in range(len(source)):
        try:convert.convert(source[:i])
        except (ValueError,struct.error,UnicodeDecodeError):refused+=1
        else:raise AssertionError('Truncated model accepted')
    for raw in [model(normal_count=1),model(shape_mode=4),model(primitive=0xb8)]:
        try:convert.convert(raw)
        except convert.Unsupported:refused+=1
        else:raise AssertionError('Unsupported source rendered as success')
    bad=bytearray(source);word(bad,8,len(bad)+1)
    try:convert.convert(bad)
    except ValueError:refused+=1
    else:raise AssertionError('Contradictory file size')
    (out/'fixture.bmd').write_bytes(source);(out/'fixture.dnp').write_bytes(native)
    (out/'fixture.native.json').write_text(json.dumps(document,indent=2)+'\n')
    files=[ROOT/'Tools/3ds'/name for name in ['j3d_native_geometry.py','native_mesh_pack.py','test_j3d_native_geometry.py']]
    receipt={'status':'pass','refused':refused,'native_sha256':hashlib.sha256(native).hexdigest(),'source_sha256':hashlib.sha256(source).hexdigest(),
             'tool_sha256':{str(p.relative_to(ROOT)):hashlib.sha256(p.read_bytes()).hexdigest() for p in files},'metadata':metadata,
             'scope':'Synthetic binary fixtures and offline source conversion only; no game, GPU, materials or animation acceptance.'}
    (out/'receipt.json').write_text(json.dumps(receipt,indent=2)+'\n');print('PASS J3D native geometry fixtures, format oracles, matrix inheritance and',refused,'refusals')

if __name__=='__main__':main()
