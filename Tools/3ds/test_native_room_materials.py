#!/usr/bin/env python3
"""Compare three room materials before and after native scheduling on the host."""
import argparse
import copy
import random
from pathlib import Path

from j3d_material_source import materials
from j3d_native_materials import Unsupported, compile_material
from list_stage_spawns import read_fst, rarc_files, yaz0
from test_j3d_native_materials import native_eval, source_eval


def compile_live(source):
    return compile_material(source, allow_normalized_arithmetic=True,
                            preserve_color_parameters=True, allow_native_temporaries=True)


def check(iso):
    rng = random.Random(2406)
    with iso.open('rb') as stream:
        files = read_fst(stream)
        def model(path, name):
            offset, size = files['/res/'+path+'.arc']
            stream.seek(offset)
            return list(materials(dict(rarc_files(yaz0(stream.read(size))))[name+'.bmd']))

        # This material overwrites a register with an authored value of 380
        # before any surviving output can use it.
        # Both editions have the same register test, with different logo names.
        unused = (model('Object/Title', 'titlelogo_r') if '/res/Object/Title.arc' in files
                  else model('Object/TitlePal', 'titlelogo_tm'))[2]
        assert unused['registers'][2][0] == 380
        original, _ = compile_live(unused)
        unused['registers'][2] = (0,0,0,0)
        assert compile_live(unused)[0] == original

        for area, index in [('F_SP102',3), ('F_SP102',4), ('F_SP103',5)]:
            source = model('Stage/'+area+'/R00_00', 'model')[index]
            compiled, info = compile_live(source)
            assert len(compiled['stages']) <= 5
            signed = copy.deepcopy(source)
            if index==3:
                # Stage 1 overwrites register 2. Only the live K1 selector
                # reaches the projector computation in this material.
                signed['konst'][1] = (256,0,0,0)
                try:
                    compile_live(signed)
                except Unsupported:
                    pass
                else:
                    raise AssertionError('An active signed konst was accepted')
            else:
                # Signed TEV registers compile to their signed forms
                # (vectors 8-16), never to the RGBA8 vector 0.
                signed['registers'][0] = (256,0,0,0)
                lowered, _ = compile_live(signed)
                vectors = {(b-1)//4 for s in lowered['stages'] for b in s.get('constant_bindings', []) if b}
                assert 0 not in vectors and vectors & {8,11,14}, vectors
            def color():
                return tuple(rng.randrange(256) for _ in range(4))
            for case in range(4096):
                params = [color() for _ in range(7)]
                source['registers'][:3] = params[:3]
                source['konst'][:] = params[3:]
                for stage in compiled['stages']:
                    for c, binding in enumerate(stage.get('constant_bindings', [])):
                        if binding:
                            slot, channel = divmod(binding-1, 4)
                            stage['constant'] &= ~(255 << (8*c))
                            stage['constant'] |= params[slot][channel] << (8*c)
                samples = {(b['image'],b['coordinate']):[x/255 for x in color()] for b in info['bindings']}
                primary = [x/255 for x in color()]
                primary[3] = (case%256)/255
                expected = source_eval(source, samples, primary)
                expected = [min(1,max(0,x)) for x in expected]
                actual = native_eval(compiled, info['bindings'], samples, primary)
                assert max(abs(x-y) for x,y in zip(expected, actual)) < 1.e-12, (area,case,expected,actual)
            print(area, index+1, 'PASS 4096 normalized color and alpha comparisons, stages',len(compiled['stages']))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--iso', required=True, type=Path)
    check(parser.parse_args().iso)
