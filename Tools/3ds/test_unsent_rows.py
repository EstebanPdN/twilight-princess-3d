"""Uniform rows the renderer leaves out are read by no vertex program.

Renderer::emit sends a draw's normal rows (u24-u47) only when it is lit or
makes a coordinate from its posed normal, and the two rows of a texture unit
(u57-u62) only when row 63 has the unit on. The registers then hold whatever
an earlier draw, or a spot light of this one, left there. Every program of
both builds runs in the host interpreter with those rows, and the matrices
past the draw's own, set to two unrelated values: the outputs must be the same
bits. The control sets a row that is read.
"""
import random
import unittest
from pathlib import Path

from caster_program import caster
from compact_rigid import compact
from distance_program import distance_program
from fast_world import fast
from paired_lights import paired
from point_program import points
from test_fast_world import NATIVE,OUTPUTS,bits,emit_rows,f32,run,sent,temporaries,vertex


# The fast world program and its controls: what each is made with.
FAST={'fast_rigid_projective':{},'fogtable_rigid_projective':dict(table=True),'eachlight_rigid_projective':dict(each=True)}


def programs():
    text={name:(NATIVE/f'{name}.v.pica').read_text() for name in
          ('scene','scene_rigid','scene_uv','scene_rigid_uv','scene_projective','scene_rigid_projective')}
    world,rigid=text['scene_projective'],text['scene_rigid_projective'];short=compact(points(rigid))
    # name: (text, vertices of one matrix, reads rows 57-63)
    return {'scene':(text['scene'],False,False),'rigid':(text['scene_rigid'],True,False),'short_rigid':(compact(text['scene_rigid']),True,False),
            'uv':(text['scene_uv'],False,True),'rigid_uv':(text['scene_rigid_uv'],True,True),'short_rigid_uv':(compact(text['scene_rigid_uv']),True,True),
            'projective':(world,False,True),'points_projective':(points(world),False,True),'distance':(distance_program(world),False,True),
            'paired':(paired(points(world)),False,True),'rigid_projective':(rigid,True,True),'points_rigid_projective':(points(rigid),True,True),
            'distance_rigid':(distance_program(rigid),True,True),'paired_rigid':(paired(points(rigid)),True,True),
            'short_rigid_projective':(short,True,True),**{name:(fast(short,**made),True,True) for name,made in FAST.items()},
            'mask':(caster(text['scene']),False,False),'mask_rigid':(caster(text['scene_rigid']),True,False)}


class UnsentRows(unittest.TestCase):
    def test_never_read(self):
        total=normals=units=0
        for name,(source,rigid,uv) in programs().items():
            g=random.Random(1000+len(name));fastest=name in FAST;world='projective' in name or 'distance' in name or 'paired' in name
            caught=0
            for case in range(60):
                lit=g.random()<.5;textures=g.choice(([],['uv0'],['uv1','uv0'],['normal'],['own'],['color'],['uv2','normal'],['uv1','own'],['uv0','uv1','uv2'])) if uv else []
                kinds=('dist','unit') if 'distance' not in name else ('dist',)
                count=g.randrange(7) if world and lit else 0
                if 'distance' in name:count,lit=g.randint(1,6),True
                u,_=emit_rows(g,lit=lit,points=[g.choice(kinds) for _ in range(count)],units=textures,
                              fog=g.choice((None,'linear','radial')) if world else None,projective=g.choice((None,None,'posed','normal' if 'own' not in textures else 'own')) if world else None)
                # Programs evaluate lights a draw does not have; a zero falloff
                # has no reciprocal in the host's arithmetic.
                for row in (68,69,84,87,90,93):u[row][:3]=[1.,f32(.04),f32(.02)]
                posed=u[63][3]==1.;wants=lit or posed # A coordinate from the vertex's own normal reads no matrix.
                matrices=g.randint(1,4);v=vertex(g);v[6]=[3.*g.randrange(matrices) for _ in range(4)]
                if not rigid and g.random()<.7:v[7]=[100.,90.,65.,0.]
                form='rows' if not fastest or posed else g.choice(('rows','posed','mirrored'))
                unsent=[*range(3*matrices,24)]
                b=loop=None
                if fastest:
                    u,b,loop=sent(u,form=form,**FAST[name])
                    if 'table' not in FAST[name]:unsent+=range(72,81) # No fog table.
                if form!='rows' or not wants:unsent+=range(24,48);normals+=1
                else:unsent+=range(24+3*matrices,48)
                off=[n for n in range(3) if not u[63][n]>0];units+=len(off) if uv else 0
                for n in off if uv else range(3):unsent+=(57+2*n,58+2*n)
                extra=dict(bools=b,ints=[loop]) if fastest else {}
                t=temporaries(g);results=[]
                for _ in range(2):
                    rows=[list(r) for r in u]
                    for row in unsent:rows[row]=[f32(g.uniform(-9,9)) for _ in range(4)]
                    out,_=run(source,v,rows,t,**extra);results.append({k:[bits(x) for x in out[k]] for k in OUTPUTS if k in out})
                self.assertEqual(*results,(name,case));total+=1
                # The control: a matrix the vertex has.
                rows=[list(r) for r in u];rows[int(v[6][0])][0]+=1
                out,_=run(source,v,rows,t,**extra);caught+={k:[bits(x) for x in out[k]] for k in OUTPUTS if k in out}!=results[0]
            self.assertGreater(caught,55,name)
        self.assertGreater(normals,200);self.assertGreater(units,500)
        print(f'\nunsent rows: {total} draws of {len(programs())} programs, {normals} without normal rows, {units} texture units off')


if __name__=='__main__':unittest.main()
