#!/usr/bin/env python3
"""Source hierarchy/sampler model and native metadata contracts; no graphics."""
from pathlib import Path
import argparse,copy,hashlib,json,os,random,struct,subprocess
import j3d_native_geometry
import j3d_native_materials
import j3d_native_model
import native_level_light
from j3d_native_geometry import sections,Unsupported
from j3d_native_model import assemble,hierarchy
from j3d_native_samplers import sampler
from native_model_plan import compile_plan
from test_j3d_native_geometry import model as geometry_fixture
from test_j3d_native_materials import source_fixture as material_fixture
ROOT=Path(__file__).resolve().parents[2]

def rebuild(blocks):
    return struct.pack('>8sII16x',b'J3D2bmd3',32+sum(map(len,blocks)),len(blocks))+b''.join(blocks)

def information(commands):
    block=bytearray(24);block[:4]=b'INF1';struct.pack_into('>I',block,20,24)
    block.extend(b''.join(struct.pack('>HH',kind,value) for kind,value in commands));block.extend(bytes((-len(block))%32));struct.pack_into('>I',block,4,len(block));return bytes(block)

def fixture():
    blocks=sections(geometry_fixture());blocks['MAT3']=sections(material_fixture())['MAT3']
    commands=[(16,0),(1,0),(17,0),(1,0),(18,0),(2,0),(16,1),(1,0),(2,0),(16,2),(1,0),(2,0),(2,0),(0,0)]
    blocks['INF1']=information(commands);tex=bytearray(84);tex[:4]=b'TEX1';struct.pack_into('>H',tex,8,2);struct.pack_into('>I',tex,12,20)
    for index in range(2):
        h=bytearray(32);h[0]=14;struct.pack_into('>HH',h,2,16,16);h[6:8]=bytes([index+1,1]);h[16]=not index;h[20:25]=bytes([5 if index==0 else 1,1,0,8 if index==0 else 0,2]);struct.pack_into('>h',h,26,-60 if index==0 else 0)
        struct.pack_into('>I',h,28,len(tex)-(20+index*32));tex[20+index*32:52+index*32]=h;tex.extend(bytes(160))
    tex.extend(bytes((-len(tex))%32));struct.pack_into('>I',tex,4,len(tex));blocks['TEX1']=bytes(tex)
    return rebuild(list(blocks.values()))

def fresh():
    """Nothing converted before is remembered: a setting or a function is another from here on."""
    for one in (j3d_native_geometry.programs,j3d_native_geometry.shaped,j3d_native_geometry.finished,j3d_native_materials.converted):one.cache_clear()

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--output',type=Path,required=True);args=p.parse_args();out=args.output.resolve();out.mkdir(parents=True,exist_ok=True)
    source=fixture();options=dict(allow_normalized_arithmetic=True,allow_sdk_sampler_model=True)
    # An alpha of 255 in every vertex, unlit, leaves that input to the fog.
    def coloured(alpha=255,channels=1,lit=0,origin=1,colour=5,tint=0):
        b=sections(geometry_fixture(color_type=colour));vertices=b['VTX1'].replace(bytes([255,0,0,255]*4),bytes([255,0,0,255]*3+[255,0,0,alpha]))
        mat=bytearray(sections(source)['MAT3']);at=len(mat);mat.extend(bytes([channels,0,0,0,lit,origin,0,0,0,0,255,255])+bytes(20))
        struct.pack_into('>I',mat,36,at);struct.pack_into('>I',mat,40,at+4);record=struct.unpack_from('>I',mat,12)[0];mat[record+2]=0;struct.pack_into('>2H',mat,record+12,tint,0)
        struct.pack_into('>I',mat,4,len(mat));b.update(VTX1=vertices,MAT3=bytes(mat),INF1=sections(source)['INF1']);return rebuild(list(b.values()))
    alphas=lambda **change:j3d_native_geometry.vertex_alphas(coloured(**change),0)
    assert alphas()==alphas(colour=0)=={255:12},'RGBA8 and RGB565'
    assert alphas(alpha=254)=={255:6,None:6} and not any((alphas(channels=0),alphas(lit=1),alphas(origin=0),j3d_native_geometry.vertex_alphas(source,0)))
    # The least of them, for the ramps of native_level_light.py; of a colour of its own, that one.
    least=lambda **change:native_level_light.raster_alpha(coloured(**change),0)
    assert [least(),least(alpha=254),least(alpha=9),least(channels=0),least(lit=1)]==[255,254,9,0,0]
    painted=sections(coloured(origin=0));mat=bytearray(painted['MAT3']);at=len(mat);mat.extend(bytes((1,2,3,77,4,5,6,88)));record=struct.unpack_from('>I',mat,12)[0]
    struct.pack_into('>I',mat,32,at);struct.pack_into('>H',mat,record+8,1);struct.pack_into('>I',mat,4,len(mat));painted['MAT3']=bytes(mat)
    assert native_level_light.raster_alpha(rebuild(list(painted.values())),0)==88
    struct.pack_into('>H',mat,record+8,65535);painted['MAT3']=bytes(mat);assert native_level_light.raster_alpha(rebuild(list(painted.values())),0)==0
    # So does their colour where a material takes it from them (tint: it has no channel).
    colours=lambda **change:j3d_native_geometry.vertex_colours(coloured(**change),0)
    assert colours()==colours(alpha=254)=={(255,0,0)} and not any((colours(tint=65535),colours(channels=0),colours(lit=1),colours(origin=0))) and alphas(tint=65535)=={255:12}
    # The shape's two groups are one piece of three matrices, one slot.
    joined=assemble(source,**options)[0]
    assert joined['schema'].endswith('/2') and len(joined['parts'])==1 and [u['palette'] for u in joined['uniforms']]==[[1,2,3]]
    # Two slots for the rest: room for two matrices keeps the groups apart.
    room=j3d_native_geometry.PALETTE;j3d_native_geometry.PALETTE=2;fresh()
    try:plan,native,receipt=assemble(source,**options)
    finally:j3d_native_geometry.PALETTE=room;fresh()
    assert len(plan['parts'])==2 and [u['palette'] for u in plan['uniforms']]==[[1,2],[1,3]]
    # A coordinate made from the normal keeps the groups apart as well.
    mapped=sections(source);mat=bytearray(mapped['MAT3']);at=struct.unpack_from('>I',mat,56)[0];assert mat[at+4:at+7]==bytes((0,0,33))
    assert not j3d_native_geometry.normal_coordinate_shapes(mapped)
    mat[at+4:at+7]=bytes((1,1,33));mapped['MAT3']=bytes(mat);assert j3d_native_geometry.normal_coordinate_shapes(mapped)=={0}
    assert [m['draw_matrix_palette'] for m in j3d_native_geometry.convert(rebuild(list(mapped.values())))[2]['meshes']]==[[0,1],[0,2]]
    # So does a blend of several passes, but in a model drawn depth first.
    compiled=j3d_native_materials.compile_material;digest=hashlib.sha256(source).hexdigest()
    for route,first,palettes in [(None,False,[[0,1,2]]),('target',False,[[0,1],[0,2]]),('intermediate',False,[[0,1],[0,2]]),('target',True,[[0,1,2]])]:
        def lowered(*a,**k):
            record,row=compiled(*a,**k);return record,dict(row,**({'route':route} if route else {}))
        fresh();j3d_native_materials.compile_material=lowered
        if first:j3d_native_geometry.DEPTH_FIRST.add(digest)
        try:assert [m['draw_matrix_palette'] for m in j3d_native_geometry.convert(source)[2]['meshes']]==palettes,(route,first)
        finally:
            j3d_native_materials.compile_material=compiled;j3d_native_geometry.DEPTH_FIRST.discard(digest);fresh()
    # Triangles of one alpha are a piece where the material has a program for
    # them (fog_in_parts): that one draws the piece, the material's own the rest.
    made=j3d_native_materials.convert;limit=j3d_native_geometry.ALONE
    def parted(*a,**k):
        packed,receipt=copy.deepcopy(made(*a,**k));own=dict(receipt['records'][0],id=1|1<<16);receipt['records'].append(own)
        receipt['materials'][0]['passes'].append(dict(id=own['id'],vertex_alpha=255,bindings=receipt['materials'][0]['bindings'],record=own));return packed,receipt
    edge=sections(coloured(alpha=254));edge['TEX1']=sections(source)['TEX1'];edge=rebuild(list(edge.values()));whole=j3d_native_geometry.convert(edge)[0]['meshes']
    corners=lambda meshes:sorted(tuple(json.dumps(m['vertices'][i],sort_keys=True) for i in m['indices'][n:n+3]) for m in meshes for n in range(0,len(m['indices']),3))
    j3d_native_materials.convert=j3d_native_model.material_convert=parted
    try:
        for least,wanted in [(6,[(None,6),(255,6)]),(7,[(None,12)])]:
            fresh();j3d_native_geometry.ALONE=least;document,_,manifest=j3d_native_geometry.convert(edge)
            assert [(g.get('vertex_alpha'),len(m['indices'])) for g,m in zip(manifest['meshes'],document['meshes'],strict=True)]==wanted
            assert corners(document['meshes'])==corners(whole) and all(set(m['indices'])==set(range(len(m['vertices']))) for m in document['meshes'])
            if len(wanted)==1:continue
            assert all(v['color'][3]==255 for v in document['meshes'][1]['vertices'])
            pieces=assemble(edge,**options)[0]
            assert pieces['schema'].endswith('/3') and [(q['mesh'],q['material']) for q in pieces['parts']]==[(1,1),(2,1|1<<16)]
    finally:j3d_native_materials.convert=j3d_native_model.material_convert=made;j3d_native_geometry.ALONE=limit;fresh()
    # Vertices hold their alpha as their colour where the program of their
    # shape reads it there (fog_in_one_draw), and nothing else changes.
    def carried(*a,**k):
        packed,receipt=copy.deepcopy(made(*a,**k));receipt['materials'][0]['alpha_as_colour']=True;return packed,receipt
    j3d_native_materials.convert=carried
    try:
        fresh();moved=j3d_native_geometry.convert(edge)[0]['meshes']
        assert moved==[dict(m,vertices=[dict(v,color=[v['color'][3]]*4) for v in m['vertices']]) for m in whole]!=whole
        assert j3d_native_geometry.convert(edge,layered=())[0]['meshes']==whole,'asked by the materials themselves (native_image_pairs)'
        try:assemble(edge,**options)
        except ValueError as error:assert 'disagree' in str(error)
        else:raise AssertionError('vertices without their program')
        j3d_native_model.material_convert=carried;assert len(assemble(edge,**options)[0]['parts'])==1
    finally:j3d_native_materials.convert=j3d_native_model.material_convert=made;fresh()
    # Version 4: up to sixteen 16-bit IDs in the bytes of eight 32-bit ones.
    # The same slots otherwise; versions before it hold eight at most.
    wide=copy.deepcopy(plan);wide['uniforms'][1]['palette']=ids=[65535,*range(2,17)]
    for schema,palette,fits in [(4,ids,True),(4,ids[:9],True),(4,ids+[17],False),(4,ids[:3]+[0],False),(3,ids[:9],False),(2,ids[:9],False),(3,ids[:8],True)]:
        wide['schema']='dusklight-native-model-plan/%d'%schema;wide['uniforms'][1]['palette']=palette
        try:wire=compile_plan(wide)
        except ValueError:assert not fits
        else:
            assert fits and len(wire)==len(native) and struct.unpack_from('<I',wire,8)[0]==schema
            at=struct.unpack_from('<I',wire,32)[0]+48;held=struct.unpack_from('<16H' if schema>=4 else '<8I',wire,at+12)
            assert struct.unpack_from('<I',wire,at+8)[0]==len(palette) and list(held)==palette+[0]*(len(held)-len(palette))
            assert wire[at+44:at+48]==native[at+44:at+48]
    assert plan['parts'][0]['samplers'][0]['wrap_s']=='mirror' and plan['parts'][0]['samplers'][1]['lod_bias']==-152 and plan['parts'][0]['samplers'][1]['last_level']==1
    assert native==compile_plan(plan) and not receipt['rendering_ready'];(out/'fixture.dnl').write_bytes(native);(out/'plan.json').write_text(json.dumps(plan,indent=2)+'\n')
    # Bit 31 of a uniform word: unit 0 reads the game's frame copy (the
    # runtime binds its frame snapshot there). Only that bit changes; it
    # needs a unit-0 coordinate and no motion track.
    flagged=copy.deepcopy(plan);flagged['uniforms'][1]['scene_snapshot']=True
    wire=compile_plan(flagged);words=struct.unpack_from('<I',native,32)[0]
    slot=lambda b,n:struct.unpack_from('<I',b,words+n*48+44)[0]
    assert slot(wire,1)==slot(native,1)|1<<31 and slot(wire,0)==slot(native,0) and not slot(native,1)>>31
    moving=copy.deepcopy(plan);moving['uniforms'][1].update(motion_code=1,vertex_color=True,coordinates=[1,2,0],scene_inputs=0,color_mask=0)
    compile_plan(moving) # A valid motion slot, refused only with the snapshot bit.
    for bad in [copy.deepcopy(flagged),copy.deepcopy(moving)]:
        bad['uniforms'][1]['scene_snapshot']=1 if bad['uniforms'][1]['motion_code']==0 else True
        try:compile_plan(bad)
        except ValueError as e:assert 'snapshot' in str(e).lower(),e
        else:raise AssertionError('Invalid scene snapshot slot admitted')
    # Bit 30 without a motion code: the images stand for the material's indirect stages.
    baked=copy.deepcopy(plan);baked['uniforms'][1]['indirect_baked']=True;wire=compile_plan(baked)
    assert slot(wire,1)==slot(native,1)|1<<30 and slot(wire,0)==slot(native,0) and not slot(native,1)>>30
    for beside in (dict(scene_snapshot=True),dict(phase_atlas=True),dict(motion_code=1,vertex_color=True,coordinates=[1,2,0],scene_inputs=0,color_mask=0)):
        bad=copy.deepcopy(baked);bad['uniforms'][1].update(beside)
        try:compile_plan(bad)
        except ValueError:pass
        else:raise AssertionError('Baked indirect stages beside another recipe admitted')
    # Independently serialized hierarchy demonstrates prepend order and the
    # parent argument's ownership, rather than a naive last-declaration walk.
    b=sections(source);joint=bytearray(b['JNT1']);struct.pack_into('>H',joint,8,3);shape=bytearray(b['SHP1']);struct.pack_into('>H',shape,8,3);mat=bytearray(b['MAT3']);struct.pack_into('>H',mat,8,3)
    b.update(JNT1=bytes(joint),SHP1=bytes(shape),MAT3=bytes(mat),INF1=information([(16,0),(1,0),(17,0),(18,0),(16,1),(1,0),(17,1),(18,1),(2,0),(17,2),(18,2),(2,0),(0,0)]))
    tree=hierarchy(b);assert tree['entries']==[(0,2,2),(0,0,0),(1,1,1)] and tree['parents']=={0:None,1:0}
    rejected=0
    for commands in [[(1,0),(0,0)],[(2,0),(0,0)],[(16,0),(1,0),(0,0)],[(16,3),(0,0)],[(99,0),(0,0)],[(16,0),(16,0),(0,0)],[(17,0),(0,0)],[(16,0),(1,0),(18,0),(2,0),(0,0)],[(16,0),(1,0),(17,0),(18,0),(18,1),(2,0),(0,0)]]:
        bad=dict(b,INF1=information(commands))
        try:hierarchy(bad)
        except ValueError:rejected+=1
        else:raise AssertionError('Invalid source hierarchy admitted')
    for change in [lambda x:x['parts'][0].update(mesh=0),lambda x:x['parts'][0].update(uniform_slot=64),lambda x:x['parts'][0].update(material=99),lambda x:x['uniforms'][0].update(palette=[0]),lambda x:x['parts'][0]['samplers'][0].update(lod_bias=4096),lambda x:x['requirements'].append('unknown'),lambda x:x['uniforms'][0].pop('material')]:
        bad=copy.deepcopy(plan);change(bad)
        try:compile_plan(bad)
        except ValueError:rejected+=1
        else:raise AssertionError('Invalid native model plan admitted')
    # Every raw bias value is checked against an independent single-precision
    # C++ source-control oracle. No unsigned float-cast UB is used in either.
    header=bytearray(32);header[6:8]=bytes((1,2));header[16]=1;header[20:25]=bytes((5,1,0,8,2));lines=[]
    filters=0
    for mode in range(6):
        for mag in range(2):
            for s in range(3):
                for t in range(3):
                    candidate=bytearray(header);candidate[6:8]=bytes((s,t));candidate[20:22]=bytes((mode,mag));native_sampler,_=sampler(bytes(candidate),2,allow_sdk_sampler_model=True)
                    assert native_sampler['wrap_s']==['clamp','repeat','mirror'][s] and native_sampler['wrap_t']==['clamp','repeat','mirror'][t]
                    assert native_sampler['magnify']==['nearest','linear'][mag] and native_sampler['minify']==['nearest','linear'][mode%2]
                    assert native_sampler['mipmap']==('linear' if mode in (4,5) else 'nearest') and native_sampler['last_level']==(0 if mode in (0,1) else 1);filters+=1
    for bias in range(-32768,32768):
        struct.pack_into('>h',header,26,bias);s,_=sampler(bytes(header),2,allow_sdk_sampler_model=True);lines.append(str(s['lod_bias']))
    (out/'bias.txt').write_text('\n'.join(lines)+'\n')
    for field,value in [(17,1),(18,1),(19,1),(22,1),(23,9),(23,24),(20,6)]:
        bad=bytearray(header);bad[field]=value
        try:sampler(bytes(bad),2,allow_sdk_sampler_model=True)
        except ValueError:rejected+=1
        else:raise AssertionError('Unconverted source sampler admitted')
    sources=[ROOT/'Source/platforms/3ds'/n for n in ['native/contracts.cpp','native/pack.cpp','native/model_plan.cpp','tests/native_model_plan_test.cpp']]
    command=['clang++','-std=c++20','-O1','-g','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I'+str(ROOT/'Source/platforms/3ds/tests/native_engine_stubs'),'-I'+str(ROOT/'Source/platforms/3ds'),'-I'+str(Path(os.environ.get('DEVKITPRO',Path.home()/'devkitpro'))/'libctru/include'),*map(str,sources),'-o',str(out/'test')]
    r=subprocess.run(command,capture_output=True,text=True,timeout=90);(out/'build.log').write_text(r.stdout+r.stderr);r.check_returncode();r=subprocess.run([str(out/'test'),str(out/'fixture.dnl'),str(out/'bias.txt')],capture_output=True,text=True,timeout=30);(out/'run.log').write_text(r.stdout+r.stderr);r.check_returncode();print(r.stdout,end='')
    files=sources+[ROOT/'Tools/3ds'/n for n in ['j3d_native_model.py','j3d_native_samplers.py','native_model_plan.py','test_native_model_plan.py']]+[ROOT/'Source/platforms/3ds/native/model_plan.hpp']
    (out/'receipt.json').write_text(json.dumps({'status':'pass','source_and_writer_refusals':rejected,'bias_values':65536,'filter_wrap_cases':filters,'source_sha256':{str(p.relative_to(ROOT)):hashlib.sha256(p.read_bytes()).hexdigest() for p in files},'scope':'Native associations, metadata and modeled source controls, not GPU/filtering/gameplay acceptance.'},indent=2)+'\n')
if __name__=='__main__':main()
