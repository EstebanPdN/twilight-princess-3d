"""Compare both source algebra and PICA instructions, independent of frame timing."""
import argparse
from pathlib import Path
import random

from paired_lights import paired
from pica_vertex_interp import Shbin,run
from test_native_shader import binary_abi
from test_native_projective_shader import inputs,spot_algebra,alpha_algebra,normal_source,ambient_from_vertex,scene_algebra
from test_point_program import compare


def verify(base,trial,name,rigid):
    a=base/f'native_points_{name}'
    b=trial/f'native_paired_{name}'
    original=a.with_suffix('.v.pica').read_text()
    candidate=paired(original)
    assert b.with_suffix('.v.pica').read_text()==candidate
    before,after=[binary_abi(p.with_suffix('.shbin'),95) for p in (a,b)]
    assert before.pop('instructions')-after.pop('instructions')==11 and before==after
    count=compare(original,candidate,rigid)
    count+=spot_algebra(candidate,rigid)+alpha_algebra(candidate,rigid)
    count+=normal_source(candidate,rigid)+ambient_from_vertex(candidate,rigid)
    scene_algebra(candidate,rigid)
    shaders=[Shbin(p.with_suffix('.shbin')) for p in (a,b)]
    saved=[]
    rng=random.Random(37)
    for n,(v,u,_,_) in enumerate(inputs()):
        if rigid:v[7]=[255.,0.,0.,0.]
        v=list(v)+[[0.]*4 for _ in range(16-len(v))]
        u.extend([[0.]*4 for _ in range(96-len(u))])
        u[52]=[.1,.2,.25,2.]
        u[81]=[-1.]*4
        for j,row in enumerate((53,55,82,85,88,91)):
            tag=(0.,.5,1.,2.)[(n+j)%4]
            u[row]=[rng.uniform(-14,14) for _ in range(3)]+[tag]
            u[row+1]=[rng.random()*.75 for _ in range(4)]
            u[68+j if j<2 else row+2]=[1.,.03,.02,1.25 if not j and n%2 else 0.]
        x,y=[run(s,s.programs[0],v,u) for s in shaders]
        assert x.outputs==y.outputs,(n,x.outputs,y.outputs)
        saved.append(x.executed-y.executed)
    assert max(saved)>0
    print('PASS',name,count,'source comparisons,',len(saved),'assembled comparisons,',
          min(saved),'to',max(saved),'fewer executed instructions in this sample')


if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('base',type=Path)
    ap.add_argument('--trial',type=Path)
    args=ap.parse_args()
    for kind in ('projective','rigid_projective'):
        verify(args.base,args.trial or args.base,kind,kind.startswith('rigid'))
