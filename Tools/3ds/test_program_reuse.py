"""Compare all outputs of every admissible transition to a wider native shader."""
from pathlib import Path
from test_native_projective_shader import inputs
from test_native_shader import execute


def main():
    source=Path(__file__).resolve().parents[2]/'Source/platforms/3ds/native'
    names=['scene','scene_rigid','scene_uv','scene_rigid_uv','scene_projective','scene_rigid_projective']
    programs=[(source/(s+'.v.pica')).read_text() for s in names]
    widths=(57,57,64,64,95,95)
    count=0
    for requested in range(6):
        for previous in range(6):
            if previous==requested or (previous%2 and not requested%2) or previous//2<requested//2:continue
            for v,u,_,_ in inputs():
                if requested%2:v[7]=[255.,0.,0.,0.]
                # Opaque base lighting is directional. Initialize each
                # previously live wider uniform exactly as Renderer::emit.
                if requested<2:u[63]=[0.]*4
                u[53][3]=u[55][3]=0.
                if requested<4:u[67]=[0.]*4
                u.extend([[0.]*4 for _ in range(11)]+[[-1.]*4]+[[0.]*4 for _ in range(13)])
                a=execute(programs[requested],v,u[:widths[requested]])
                b=execute(programs[previous],v,u[:widths[previous]])
                for name in ('outpos','outcolor','outtex0','outtex1','outtex2'):
                    if a[name]!=b[name]:raise ValueError((requested,previous,count,name,a[name],b[name]))
                count+=1
    print('PASS',count,'equal shader outputs across compatible program changes')


if __name__=='__main__':main()
