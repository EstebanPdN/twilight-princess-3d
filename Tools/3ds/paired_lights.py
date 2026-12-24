"""Preserve point-program arithmetic and reuse the two PICA compare lanes."""
import argparse
from pathlib import Path
import re


def paired(source):
    # r15.x is the constant zero. Reserve y for the distance threshold.
    code=[s.partition(';')[0].strip() for s in source.splitlines()]
    if code.count('mov r15, k.xxxx')!=1 or any('r15' in s and s!='mov r15, k.xxxx' and
            not re.search(r'\br15\.x$',s) for s in code):
        raise ValueError('r15 no longer a zero-only register')
    lines=source.splitlines()
    lines[code.index('mov r15, k.xxxx')]='    mov r15, k.xyxx'
    first=code.index('cmp u[53].w, gt, gt, r15.x')
    end=code.index('cmp u[91].w, gt, gt, r0.w')
    for op in code[first:end]:
        if re.match(r'\w+ r12(?:,|\.[xyzw]*x)',op) and op!='mov r12.x, k.y':
            raise ValueError('r12.x clobbered between lights')
    for row in (53,55,82,85,88,91):
        enable=code.index(f'cmp u[{row}].w, gt, gt, r15.x')
        distance=code.index(f'cmp u[{row}].w, ge, ge, r0.w')
        if not (code[enable+1]=='ifc cmp.x' and code[distance+1:distance+3]==['ifc cmp.x','mov r12.x, k.y']
                and enable+2<distance<end and all(not op or op.split()[0] in ('add','dp3','max','rsq','mul')
                    for op in code[enable+2:distance])):
            raise ValueError('unverified distance flag lifetime')
        # Tag 0 = directional or absent, .5 = unit, 1 = distance, 2 = spot.
        lines[enable]=lines[enable].replace(code[enable],f'cmp u[{row}].w, gt, ge, r15.xyxx')
        lines[distance]=lines[distance+2]=''
        lines[distance+1]=lines[distance+1].replace('cmp.x','cmp.y')
    lines.insert(first,'            mov r12.x, k.y')
    return '\n'.join(lines)+'\n'


if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('source',type=Path)
    ap.add_argument('output',type=Path)
    args=ap.parse_args()
    args.output.write_text(paired(args.source.read_text()))
