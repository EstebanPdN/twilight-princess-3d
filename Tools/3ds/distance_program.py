"""PICA variant for a contiguous array of two to six distance lights."""
import argparse
from pathlib import Path


def distance_program(source):
    lines=source.splitlines()
    begin,=[i for i,s in enumerate(lines) if s.strip()=='cmp u[53].w, gt, gt, r15.x']
    after,=[i for i,s in enumerate(lines) if s.strip()=='min r4, k.y, r4']
    if not begin<after or lines[after-1]!='        .end':
        raise ValueError('Unexpected PICA lighting layout')
    # The owner validates the light type once per draw. Preserve the order
    # of additions to r4, the original direction normalization and the
    # multiply by the reciprocal of K0 + K1*d + K2*d*d. The two mandatory
    # lights need no enable branch. u52.w masks stale extension uniforms.
    body=[]
    for i,(row,distance) in enumerate(((53,68),(55,69),(82,84),(85,87),(88,90),(91,93))):
        prefix=' '*12
        if i==2:
            body+=['            cmp u[52].w, gt, gt, r0.w','            ifc cmp.x']
        if i>=2:prefix+='    '
        if i>2:
            body.extend((prefix+f'cmp u[{row}].w, gt, gt, r15.x',prefix+'ifc cmp.x'))
            prefix+='    '
        ops=[f'add r11.xyz, u[{row}], -r0',
             'dp3 r12.z, r11, r11','max r12.z, k.w, r12.z','rsq r13.x, r12.z',
             'mov r12.x, k.y','mul r12.y, r12.z, r13.x',f'dp3 r13.y, u[{distance}], r12',
             'mul r11.xyz, r11, r13.x','rcp r13.y, r13.y','dp3 r3.x, r11, r1',
             'mul r3.x, r3.x, r13.y','max r3.x, k.x, r3.x',f'mul r2, u[{row+1}], r3.x',
             'add r4, r4, r2']
        if not all(op in source for op in ops):raise ValueError('Unexpected source arithmetic')
        body.extend(prefix+op for op in ops)
        if i>2:body.append('                .end')
    body.append('            .end')
    lines[begin:after-1]=body
    # These branches are always taken on a lit draw, including the
    # per-influence transforms. Preserve the zero-weight and zero-normal
    # guards. Eliminate only tests of the draw-wide illumination flag.
    removed=0
    for at in range(len(lines)-1,-1,-1):
        if lines[at].strip() not in ('cmp u[52].w, ne, ne, r15.x','cmp u[52].w, gt, gt, r15.x'):continue
        indent=lines[at].split('cmp')[0]
        if lines[at+1]!=indent+'ifc cmp.x':raise ValueError('Unrecognized lit branch')
        end=lines.index(indent+'.end',at+2)
        if indent+'.else' in lines[at:end]:raise ValueError('Unexpected alternate path')
        del lines[end]
        del lines[at:at+2]
        removed+=1
    if removed not in (2,5):raise ValueError('Wrong skeleton branch count')
    return '\n'.join(lines)+'\n'


if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('source',type=Path)
    ap.add_argument('output',type=Path)
    args=ap.parse_args()
    args.output.write_text(distance_program(args.source.read_text()))
