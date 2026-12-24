"""Exercise rigid and weighted caster positions and the assembled shader ABI."""
from pathlib import Path
import argparse
import math
from caster_program import caster
from test_native_shader import fixtures,execute,binary_abi


def check(build):
    base=Path(__file__).resolve().parents[2]/'Source/platforms/3ds/native'
    for name,kind in [('scene','weighted'),('scene_rigid','rigid')]:
        original=(base/(name+'.v.pica')).read_text()
        short=caster(original)
        n=0
        for v,u,_,_ in fixtures():
            if kind=='rigid':v[7]=[255.,0.,0.,0.]
            u[52][3]=0.
            for caster_tile in (False,True):
                if caster_tile:
                    u[50]=[0.,0.,0.,-0.5];u[51]=[0.,0.,0.,1.]
                before=execute(original,v,u);after=execute(short,v,u)
                assert before['outpos']==after['outpos']
                assert after['outcolor']==[1.]*4 and after['outtex0']==[0.,0.,1.,0.]
                assert after['outtex1']==after['outtex2']==[0.]*4
                poison=[math.nan,-math.inf,math.inf,math.nan]
                inactive=execute(short,[poison if 1<=i<=5 else x for i,x in enumerate(v)],
                                 [poison if 24<=i<48 or i>=52 else row for i,row in enumerate(u)])
                for field in ('outpos','outcolor','outtex0','outtex1','outtex2'):
                    assert inactive[field]==after[field]
                n+=1
        first=binary_abi(build/('native_'+name+'.shbin'))
        second=binary_abi(build/('native_mask_'+kind+'.shbin'))
        a=first.pop('instructions');b=second.pop('instructions')
        assert first==second and b<a
        print(kind,n,'positions match, static instructions',a,'to',b)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('build',type=Path)
    check(p.parse_args().build)
