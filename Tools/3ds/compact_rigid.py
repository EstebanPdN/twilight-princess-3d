"""Build an optional PICA program for vertices with one full weight.

Only the first position and normal transform change. Preserve the original
interface, including the input carrying the motion stream on rigid meshes.
"""
from pathlib import Path
import argparse


def compact(text):
    start=text.index('    mov r0, k.xxxx')
    end=text.index('    mov r0.w, k.y',start)
    head=text[start:end]
    for instruction in ('mov r0, k.xxxx','mul r3.x, k.z, v7.x',
                         'mul r2.xyz, r2, r3.x','add r0.xyz, r0, r2','add r1.xyz, r1, r2'):
        lines=[row for row in head.splitlines(keepends=True) if row.strip()==instruction]
        if len(lines)!=(2 if instruction.startswith('mul r2.') else 1):
            raise ValueError(f'Unknown single-weight program at {instruction}')
        for row in lines:head=head.replace(row,'',1)
    for lane in 'xyz':
        for op,reg in [('dp4','r0'),('dp3','r1')]:
            needle=f'{op} r2.{lane}, u[a0.x+'
            if head.count(needle)!=1:raise ValueError('Expected independent dot products')
            head=head.replace(needle,f'{op} {reg}.{lane}, u[a0.x+')
    return text[:start]+head+text[end:]


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('source',type=Path)
    p.add_argument('output',type=Path)
    args=p.parse_args()
    args.output.write_text(compact(args.source.read_text()))
