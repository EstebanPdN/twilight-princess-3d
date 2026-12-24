"""Compare all outputs and the assembled interface of the rigid cost probe."""
import argparse
from pathlib import Path

from compact_rigid import compact
from point_program import points
from test_point_program import compare
from test_native_projective_shader import inputs, ambient_from_vertex, spot_algebra, alpha_algebra, normal_source
from test_native_shader import execute, binary_abi


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('build',type=Path)
    a=parser.parse_args()
    native=Path(__file__).resolve().parents[2]/'Source/platforms/3ds/native'
    for name,limit in (('rigid',57),('rigid_uv',64),('rigid_projective',95)):
        original=(native/f'scene_{name}.v.pica').read_text()
        if limit==95:original=points(original)
        candidate=compact(original)
        assert (a.build/f'native_short_{name}.v.pica').read_text()==candidate
        count=0
        for v,u,_,_ in inputs():
            v[7]=[255.,0.,0.,0.]
            u.extend([[0.]*4 for _ in range(11)]+[[-1.]*4]+[[0.]*4 for _ in range(13)])
            expected=execute(original,v,u[:limit])
            actual=execute(candidate,v,u[:limit])
            for field in ('outpos','outcolor','outtex0','outtex1','outtex2'):
                assert expected[field]==actual[field],(name,count,field,expected[field],actual[field])
            count+=1
        if limit==95:
            count+=compare(original,candidate,True)
            count+=spot_algebra(candidate,True)+alpha_algebra(candidate,True)
            count+=normal_source(candidate,True)+ambient_from_vertex(candidate,True)
        family='points' if limit==95 else 'scene'
        before=binary_abi(a.build/f'native_{family}_{name}.shbin',limit)
        after=binary_abi(a.build/f'native_short_{name}.shbin',limit)
        delta=before.pop('instructions')-after.pop('instructions')
        assert after==before and delta==6
        print('PASS',name,count,'host cases, same interface,',delta,'instructions removed')


if __name__=='__main__':
    main()
