"""Compare the ordinary PICA program against its distance-only branch."""
from pathlib import Path
import argparse
import random
from distance_program import distance_program
from test_native_projective_shader import inputs
from test_native_shader import binary_abi, execute


def compare(source,alternate,rigid):
    rng=random.Random(42019)
    checks=0
    for count in range(2,7):
        for i,(v,rows,_,_) in enumerate(inputs()):
            if rigid:v[7]=[255.,0.,0.,0.]
            if i%13==0:v[1]=[0.,0.,0.,0.]
            rows.extend([[0.]*4 for _ in range(11)]+[[-1.]*4]+[[0.]*4 for _ in range(13)])
            rows[52]=[.125,.25,.475,2. if count>2 else 1.]
            rows[81]=([-2.,-2.,0.,-1.] if i%3==1 else [0.,.3,.5,.7] if i%3==2 else [-1.]*4)
            for n,at in enumerate([53,55,82,85,88,91]):
                if n>=count:
                    if count==2:rows[at]=[9.,10.,12.,2.]  # stale values on a shorter draw
                    continue
                rows[at]=[rng.uniform(-30,30) for _ in range(3)]+[1.]
                rows[at+1]=[rng.random()*.4 for _ in range(4)]
                rows[68+n if n<2 else at+2]=[1.,.03125,.002,1.25 if n==0 and i%2 else 0.]
            before,after=execute(source,v,rows),execute(alternate,v,rows)
            for key in ('outpos','outcolor','outtex0','outtex1','outtex2'):
                assert before[key]==after[key],(count,i,rigid,key,before[key],after[key])
            checks+=1
    return checks


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('build',nargs='?',type=Path)
    b=ap.parse_args().build
    for kind in ('projective','rigid_projective'):
        src=Path(__file__).resolve().parents[2]/'Source/platforms/3ds/native'/f'scene_{kind}.v.pica'
        source=src.read_text()
        alternate=distance_program(source)
        checks=compare(source,alternate,kind.startswith('rigid'))
        print('PASS',kind,checks,'identical distance-light draws')
        if b:
            before=binary_abi(b/f'native_scene_{kind}.shbin',95)
            after=binary_abi(b/f'native_distance_{kind}.shbin',95)
            assert (b/f'native_distance_{kind}.v.pica').read_text()==alternate
            saved=before.pop('instructions')-after.pop('instructions')
            assert before==after and saved>0
            print('PASS',kind,'same ABI, removed',saved,'words')


if __name__=='__main__':main()
