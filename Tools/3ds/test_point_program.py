"""Check assembled lighting ABI, output equality and mixed light encodings."""
import argparse
from pathlib import Path
import random

from point_program import points
from test_native_projective_shader import (
    inputs, spot_algebra, alpha_algebra, normal_source, ambient_from_vertex, scene_algebra)
from test_native_shader import binary_abi,execute


def compare(original,modified,rigid):
    g=random.Random(304)
    count=0
    for index,(v,u,_,_) in enumerate(inputs()):
        if rigid:v[7]=[255.,0.,0.,0.]
        u.extend([[0.]*4 for _ in range(11)]+[[-1.]*4]+[[0.]*4 for _ in range(13)])
        u[52]=[.1,.2,.25,2.]
        # Rigid helpers use spot rows only when there are up to four
        # palette matrices. The host also exercises the full input palette.
        for j,at in enumerate((53,55,82,85,88,91)):
            kind=(0.,.5,1.,2.)[(j+index)%4]
            u[at]=[g.uniform(-10,10) for _ in range(3)]+[kind]
            u[at+1]=[g.random()*.75 for _ in range(4)]
            u[68+j if j<2 else at+2]=[1.,.03,.02,1.25 if not j and index%2 else 0.]
        a=execute(original,v,u);b=execute(modified,v,u)
        for key in ('outpos','outcolor','outtex0','outtex1','outtex2'):
            assert a[key]==b[key],(key,a[key],b[key])
        count+=1
    return count


def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('build',type=Path)
    a=ap.parse_args()
    native=Path(__file__).resolve().parents[2]/'Source/platforms/3ds/native'
    for name,rigid in [('projective',False),('rigid_projective',True)]:
        source=(native/f'scene_{name}.v.pica').read_text()
        candidate=points(source)
        count=compare(source,candidate,rigid)
        count+=spot_algebra(candidate,rigid)+alpha_algebra(candidate,rigid)
        count+=normal_source(candidate,rigid)+ambient_from_vertex(candidate,rigid)
        scene_algebra(candidate,rigid)
        before=binary_abi(a.build/f'native_scene_{name}.shbin',95)
        after=binary_abi(a.build/f'native_points_{name}.shbin',95)
        assert (a.build/f'native_points_{name}.v.pica').read_text()==candidate
        delta=before.pop('instructions')-after.pop('instructions')
        assert before==after and delta>0,(before,after,delta)
        print('PASS',name,count,'lighting cases, same ABI,',delta,'program words removed')


if __name__=='__main__':main()
