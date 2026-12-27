"""Straight programs of the fast world program's most common draws.

The fast program (fast_world.py) asks sixteen bools on its way: each `ifu` waits
for what is in flight and keeps the instructions of one block from filling the
waits of another. A draw's bools are known before it starts, so the cases that
make up most of the game's vertices get a program of their own here: the
instructions the fast one would run, no others, all in the best order
(vertex_schedule.py). Each does the same operations on the same values.
"""
from vertex_schedule import Instruction,order,parse,split

# What the block of b7 (texture generation) finds in its rows, by form: lanes
# with one value. The renderer checks them (native/fast_world.hpp straight()).
# plain: b7 off. shadow: unit 0 projected from the vertex's own position, unit 1
# from the first coordinates. mirror: unit 1 from the posed normal.
FORMS={
    'plain':{},
    'shadow':{(63,0):0,(63,1):1,(63,2):0,(63,3):0,(59,3):0,(67,1):1,(67,0):0,(94,3):0,'v7.w':0},
    'mirror':{(63,0):0,(63,1):2,(63,2):0,(63,3):1,(67,1):0,(94,3):0,'v7.w':0},
}
# (bools, form), the most used last (13 places of the game, 2026-12-27): there
# they overlap the least of the fast program (native/pica_direct.hpp SharedCode).
CASES=[(0x138b,'shadow'),(0x1303,'plain'),(0x430f,'plain'),(0x4303,'plain'),(0x630e,'plain'),(0x1383,'shadow'),(0x438f,'mirror')]
# What the compares of that block have on the right.
RIGHT={'r15.x':0,'r0.w':1,'r14.z':1,'r9.w':1,'r14.w':2}


def compare(i,form):
    """The first result of a `cmp` that the form decides, or None."""
    a,op,_,b=i.args
    if a=='v7.w':left=form.get(a)
    elif a.startswith('u[') and a[2].isdigit():left=form.get((int(a[2:a.index(']')]),'xyzw'.index(a[-1])))
    else:return None
    if left is None or b not in RIGHT:return None
    return {'gt':left>RIGHT[b],'ge':left>=RIGHT[b],'lt':left<RIGHT[b]}[op]


def known(items,bools,form={},last=None):
    """The instructions that run with these bools and this form, or None: something else decides too."""
    out=[]
    for x in items:
        if isinstance(x,Instruction):
            if x.op=='cmp':last=compare(x,form)
            out.append(x);continue
        kind,name=x.head.split(' ')
        if kind=='ifu':yes=bools>>int(name[1:])&1
        elif x.head=='ifc cmp.x' and last is not None:yes=last
        else:return None
        part=known(x.body if yes else x.other or [],bools,form,last)
        if part is None:return None
        out+=part
    return out


def needed(run):
    """`run` without what no output comes from."""
    live=set();out=[]
    for x in reversed(run):
        if x.target and x.target.startswith('out') or x.writes&live:
            out.append(x);live=(live-x.writes)|x.reads
    return out[::-1]


def straight(source,bools,width=60,form='plain'):
    """(cycles, lines) of the program `source` for these bools, or None."""
    run=known(parse(split(source)[1]),bools,FORMS[form])
    return run and order(needed(run),set(),width)
