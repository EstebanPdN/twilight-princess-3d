"""Generate white-only shadow programs from the renderer's skinning equations."""
import argparse
from pathlib import Path


def caster(source):
    lines=source.splitlines()
    # Preserve arithmetic, palette addresses, sums and the order of the
    # projection rows. Never assume a 255 weight normalizes to exactly one.
    end,=[i for i,line in enumerate(lines) if line.strip()=='dp4 r8.w, u[51], r0']
    lines=lines[:end+1]
    cuts=0
    for i in range(len(lines)-1,-1,-1):
        if lines[i].strip()!='cmp u[52].w, gt, gt, r15.x':continue
        prefix=lines[i].split('cmp')[0]
        if lines[i+1]!=prefix+'ifc cmp.x':raise ValueError('unknown normal path')
        stop=lines.index(prefix+'.end',i+1)
        if 'add r1.xyz, r1, r2' not in lines[stop-1]:raise ValueError('not a normal sum')
        del lines[i:stop+1]
        cuts+=1
    if cuts not in (1,4):raise ValueError('unexpected palette size')
    lines.remove('    mov r1, k.xxxx')
    if cuts==1:lines.remove('    mov r15, k.xxxx')
    # The fragment stage replaces both RGB and alpha with constant white.
    # Write each mapped register exactly once even when no unit samples it.
    lines+=['    mov outpos, r8','    mov outcolor, k.yyyy','    mov outtex0, k.xxyx',
            '    mov outtex1, k.xxxx','    mov outtex2, k.xxxx','    end','.end']
    return '\n'.join(lines)+'\n'


if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('source',type=Path)
    ap.add_argument('output',type=Path)
    args=ap.parse_args()
    args.output.write_text(caster(args.source.read_text()))
