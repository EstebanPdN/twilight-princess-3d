"""Build the same PICA lighting equation with optional angular attenuation."""
import argparse
from pathlib import Path


def points(text):
    # The native position.w tags are 0 directional, .5 unit attenuation,
    # 1 distance only, 2 distance and angle. A distance-only light should
    # not need the dot products for an absent cone. Preserve add/subtract
    # rounding and the original order of additions to the lit colour.
    lines=text.splitlines()
    for row in (53,55,82,85,88,91):
        start,=[n for n,x in enumerate(lines) if x.strip()==f'mov r12.w, u[{row}].w']
        end,=[n for n in range(start,start+16) if lines[n].strip()=='mul r13.y, r13.y, r12.y']
        if not (lines[start-1].strip().startswith('; Spot term') and
                lines[start+1].strip()=='slt r12.w, k.y, r12.w' and
                lines[end-2].strip()=='mul r12.y, r12.y, r12.w' and
                lines[end+1].strip()=='.end' and lines[end+2].strip()=='dp3 r3.x, r11, r1' and
                lines[end+3].strip()=='mul r3.x, r3.x, r13.y'):
            raise ValueError('Unrecognized point-light block')
        indent=lines[start][:len(lines[start])-len(lines[start].lstrip())]
        first,=[i for i in range(start-12,start) if lines[i].strip()=='mov r13.y, k.y']
        # Compute diffuse after normalizing the vector. The unit path then
        # has nothing more to do. The angular path multiplies by a factor
        # of one in the original, so the selection multiply disappears.
        lines[first]=lines[end+2]
        angle=['    '+x for i,x in enumerate(lines[start+2:end+1],start+2) if i!=end-2]
        lines[start-1:end+4]=[
            indent+f'cmp u[{row}].w, gt, gt, r0.w',
            indent+'ifc cmp.x',*angle,indent+'.end',
            indent+'mul r3.x, r3.x, r13.y',lines[end+1]]
    return '\n'.join(lines)+'\n'


if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('source',type=Path);ap.add_argument('output',type=Path)
    a=ap.parse_args()
    a.output.write_text(points(a.source.read_text()))
