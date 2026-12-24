"""The billboard program against the draw it replaces (A/B "boards").

Without the switch, a billboard record's four corners are expanded on the
CPU (native/billboards.hpp expand) and drawn by the compact rigid program
(slot 1, compact_rigid.py of scene_rigid.v.pica) with the flat draw's rows:
the identity palette, the projection at u48 and an unlit u52. With it,
billboard.v.pica builds each corner from the record and a corner number.
Both run here in the host float32 interpreter (test_native_shader.py) on the
same records, frames and leftover temporaries: colours and texture
coordinates must be bit-identical, positions equal up to the order of the
sums. Also the output rule (each output component written once).

Run: python3 -m unittest test_billboard_program   (from Tools/3ds)
"""
from pathlib import Path
import random
import struct
import unittest

from compact_rigid import compact
from test_native_shader import execute
from test_fast_world import output_rule, temporaries

ROOT=Path(__file__).resolve().parents[2]
NATIVE=ROOT/'Source/platforms/3ds/native'
AXIS='xyzw'


def f32(x):return struct.unpack('<f',struct.pack('<f',x))[0]


def settle(x):
    """billboards::settle: magnitudes under 2^-62 written as zero."""
    bits=struct.unpack('<I',struct.pack('<f',x))[0]&0x7fffffff
    return 0. if bits and bits<0x20800000 else x


# Each corner's signs (sx, sy, sk, st): the mist, the snow, the upright spores.
CORNERS=[[[-1,1,0,0],[1,1,0,0],[1,-1,0,0],[-1,-1,0,0]],[[1,1,-1,0],[-1,1,0,0],[-1,-1,0,0],[1,-1,-1,0]],
         [[-1,0,-1,-1],[1,0,-1,-1],[1,0,1,1],[-1,0,1,1]]]


def frame(g,kind):
    axes=[[f32(g.uniform(-1,1)) for _ in range(3)] for _ in range(3)]
    corner=CORNERS[kind]
    last=255/256
    st=[[0,0],[last,0],[last,last],[0,last]]
    uv=[[[f32(st[k][0]*g.uniform(.25,1)),f32(1-st[k][1]*g.uniform(.25,1))],
         [f32(g.uniform(-2,2)),f32(g.uniform(-2,2))],[f32(g.uniform(-2,2)),f32(g.uniform(-2,2))]] for k in range(4)]
    return axes,corner,uv


def rows(axes,corner,uv):
    """billboards::rows in float32."""
    axisX,axisY,axisZ=axes
    out=[[0.]*4 for _ in range(24)]
    for k in range(4):
        for i in range(3):
            out[k][i]=f32(f32(corner[k][0]*axisX[i])+f32(corner[k][1]*axisY[i]))
            out[4+k][i]=f32(corner[k][2]*axisY[i])
            out[16+k][i]=f32(corner[k][3]*axisZ[i])
        out[8+k]=[uv[k][0][0],uv[k][0][1],1.,0.]
        out[12+k]=[uv[k][1][0],uv[k][1][1],0.,0.]
        out[20+k]=[uv[k][2][0],uv[k][2][1],0.,0.]
    return out


def projection(g):
    p=[[f32(g.uniform(-2,2)) for _ in range(4)] for _ in range(4)]
    p[3]=[0.,0.,-1.,0.]
    return p


def rigid_rows(view):
    """The flat draw's rows for the compact rigid program (57)."""
    u=[[0.]*4 for _ in range(57)]
    for r in range(3):u[r][r]=1.;u[24+r][r]=1.
    for r in range(4):u[48+r]=list(view[r])
    u[52]=[.25,.5,.75,0.]                     # ambient, unlit (w = 0)
    return u


class BillboardProgram(unittest.TestCase):
    def test_output_rule(self):
        self.assertEqual(output_rule((NATIVE/'billboard.v.pica').read_text()),[])

    def test_same_corners_as_expanded(self):
        board=(NATIVE/'billboard.v.pica').read_text()
        rigid=compact((NATIVE/'scene_rigid.v.pica').read_text())
        g=random.Random(20261220)
        worst=0.
        for trial in range(300):
            kind=trial%3
            axes,corner,uv=frame(g,kind)
            r=rows(axes,corner,uv)
            view=projection(g)
            ub=[[0.]*4 for _ in range(52)]
            ub[:24]=r
            for n in range(4):ub[48+n]=list(view[n])
            ur=rigid_rows(view)
            centre=[f32(g.uniform(-3000,3000)) for _ in range(3)]
            size=f32(g.uniform(.5,900))
            skew=f32(g.uniform(0,400)) if kind else 0.
            turn=f32(g.uniform(-400,400)) if kind==2 else 0.
            color=[float(g.randrange(256)) for _ in range(4)]
            for k in range(4):
                # expand(): float32, ((centre + size * offset) + skew * lean) + turn * turned.
                position=[settle(f32(f32(f32(centre[i]+f32(size*r[k][i]))+f32(skew*r[4+k][i]))+f32(turn*r[16+k][i]))) for i in range(3)]
                expanded=[position+[1.],[0.,0.,0.,1.],
                          [uv[k][0][0],uv[k][0][1],0.,1.],[uv[k][1][0],uv[k][1][1],0.,1.],[uv[k][2][0],uv[k][2][1],0.,1.],
                          list(color),[0.,0.,0.,0.],[255.,0.,0.,0.]]
                record=[centre+[size],[skew,turn,0.,1.],list(color),[float(k),0.,0.,1.]]
                t=temporaries(g)
                a=execute(rigid,expanded,[list(x) for x in ur],temporaries=t)
                b=execute(board,record,[list(x) for x in ub],temporaries=t)
                self.assertEqual(a['outcolor'],b['outcolor'])
                self.assertEqual(a['outtex0'][:3],b['outtex0'][:3])
                self.assertEqual(a['outtex1'][:2],b['outtex1'][:2])
                self.assertEqual(a['outtex2'][:2],b['outtex2'][:2])
                # Each position within a few float steps of its largest term,
                # then through the projection's dot product.
                spread=[abs(centre[i])+abs(size*r[k][i])+abs(skew*r[4+k][i])+abs(turn*r[16+k][i]) for i in range(3)]+[1.]
                for i in range(3):self.assertLessEqual(abs(b['r0'][i]-position[i]),4e-7*spread[i]+1e-30)
                self.assertEqual(b['r0'][3],1.)
                for lane in range(4):
                    scale=sum(abs(view[lane][i])*spread[i] for i in range(4))
                    error=abs(a['outpos'][lane]-b['outpos'][lane])
                    worst=max(worst,error/(scale or 1.))
                    self.assertLessEqual(error,1e-6*scale+1e-30)
        print(f'billboard program: 1200 corners, colours and coordinates bit-identical, positions within {worst:.2e} of the expanded draw')


if __name__=='__main__':unittest.main()
