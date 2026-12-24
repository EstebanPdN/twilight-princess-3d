"""Build the fast form of the compact rigid world program (diagnostic A/B).

Input: native_short_rigid_projective.v.pica (slot 8 of the diagnostic table,
slot 5 of the regular one). Output: the same equations with fewer executed
instructions per vertex. Every change is exact but the radial fog and, in the
last bits, the pair of lights; test_fast_world.py runs both programs on many
draws and compares every other mapped output bit for bit.

- Draw-constant compares become bool uniforms: `cmp X` + `ifc cmp.x` turns
  into `ifu bN` (FLAGS). The renderer decides each bit once per draw from the
  same rows (native/fast_world.hpp; the test reads that table).
- One bool (b7) gates the rare tail (texture generation, projection, warp
  offset and motion): it runs only when one of its own compares (TAIL) can
  hold. Without it the texture coordinates go straight to their outputs.
- Lights 3 to 6 are one block in a loop over i0 (aL steps of 3 over rows 82,
  85, 88, 91): the source's own without its enable test, as the live lights
  come first (native/fast_world.hpp flags).
- One or two lights without a cone come as a pair, a lane each (pair, b12):
  the source's formula in another order. A lit alpha is worked out inside b6
  alone, and only there may lights 3 to 6 follow.
- The control of A/B "eachlight" (diagnostic slot 20) has every light on its
  own: b12 there marks a draw whose lights are all distance-only points (w =
  1), which run without their type compares, each the source's own block with
  its compares evaluated for w = 1 (specialize).
- A draw without normal rows (contracts.hpp NormalForm) poses its normal by
  the cofactors of its position matrix: b13 instead of b0, with b15 where a
  matrix of the draw is mirrored (pose).
- A coordinate made from the posed normal takes the one the lights had, not a
  second one from the normal rows (normals).
- A spot light one by one: its direction and coefficients are read from the
  row its w names (w > 1), not from the light's fixed palette rows: a draw of
  more than four matrices has them elsewhere (spots).
- Four lights at once, cones and all, and up to four more one by one (quad,
  b14), where that costs less (light_rows.hpp packLights); b12 then for the
  cones that are no line of their cosine and for a fifth one. The compact
  program does not have this: test_light_rows.py compares it with GX's own
  formula.
- Radial fog in closed form (fog), its ten table rows unread. The control of
  A/B "fogtable" keeps the table (fog_table, diagnostic slot 19).
- r12.x = 1 is written once per lit vertex instead of once per light;
  u68.w - 1 reads r0.w (1); position and UV inputs are read whole (3- and
  2-component attributes: the PICA's loader fills w = 1, z = 0); the outputs
  that a branch finishes are written there, once, so every output component is
  still written exactly once.

Raises ValueError on any source layout it was not written for.
"""
from pathlib import Path
import argparse
import re

# Bit, the compare its `ifu` replaces (followed by `ifc cmp.x`), and the bit
# that must hold for the program to read it (None: always read). The C++
# table in native/fast_world.hpp must say the same (test_fast_world.py).
FLAGS=((0,'cmp u[52].w, ne, ne, r15.x',None),
       (1,'cmp u[52].w, gt, gt, r15.x',None),
       (2,'cmp u[81].x, ge, ge, r15.x',None),
       (3,'cmp u[81].w, ge, ge, r15.x',None),
       (4,'cmp u[81].x, lt, lt, -r0.w',1),
       (5,'cmp u[52].w, gt, gt, r0.w',1),
       (6,'cmp u[68].w, gt, gt, r15.x',1),
       (8,'cmp u[67].z, gt, gt, r15.x',None),
       (9,'cmp u[70].w, gt, gt, r15.x',8),
       (10,'cmp u[94].x, gt, gt, r15.x',8),
       (11,'cmp u[81].w, gt, gt, r0.w',8))
# b7: the top-level compares of the tail. Nothing else in the tail runs
# outside their blocks, so the tail does nothing when none of them holds.
TAIL=('cmp u[63].w, gt, gt, r15.x','cmp u[63].x, gt, gt, r15.x','cmp u[63].y, gt, gt, r15.x',
      'cmp u[63].z, gt, gt, r15.x','cmp u[67].y, gt, gt, r15.x','cmp u[94].w, gt, gt, r15.x',
      'cmp v7.w, gt, gt, r15.x')
TAIL_BIT,DISTANCE_BIT,FOG_BIT,POSED_BIT,QUAD_BIT,TURNED_BIT=7,12,8,13,14,15
# Lights: position row, colour row, falloff row.
LIGHTS=((53,54,68),(55,56,69),(82,83,84),(85,86,87),(88,89,90),(91,92,93))


def sub(text,old,new,count=1):
    found=text.count(old)
    if found!=count:raise ValueError(f'Unknown world program: {old.strip()!r} found {found} times, expected {count}')
    return text.replace(old,new)


def writes(line,register,lane):
    """True when the instruction `line` writes `lane` of `register`."""
    op,_,args=line.partition(' ')
    if op=='cmp' or not args:return False
    name,_,mask=args.split(',',1)[0].strip().partition('.')
    return name==register and (not mask or lane in mask)


def instructions(lines):
    """The non-comment, non-blank lines, stripped."""
    out=[]
    for line in lines:
        s=line.split(';',1)[0].strip()
        if s:out.append(s)
    return out


def block_end(lines,start):
    """Index of the `.end` that closes the block opened at lines[start]."""
    depth=0
    for i in range(start,len(lines)):
        s=lines[i].split(';',1)[0].strip()
        if s.startswith(('ifc ','ifu ','for ')):depth+=1
        elif s=='.end':
            depth-=1
            if depth==0:return i
            if depth<0:break
    raise ValueError('Unbalanced block in the world program')


def specialize(lines,known):
    """The instructions a straight run of `lines` executes when every compare
    in it has the outcome `known` gives (a compare not in `known` raises)."""
    out=[];stack=[];active=True;condition=None
    for s in instructions(lines):
        if s.startswith('cmp '):
            if active:
                if s not in known:raise ValueError(f'Unknown compare in a light block: {s}')
                condition=known[s]
            continue
        if s.startswith('ifc '):
            if s!='ifc cmp.x':raise ValueError(f'Unknown condition in a light block: {s}')
            stack.append((active,bool(condition)));active=active and bool(condition);continue
        if s=='.else':
            parent,taken=stack[-1];active=parent and not taken;continue
        if s=='.end':
            active=stack.pop()[0];continue
        if active and s.startswith(('ifu ','for ','mova ','call')):raise ValueError(f'Unexpected flow in a light block: {s}')
        if active:out.append(s)
    if stack:raise ValueError('Unbalanced light block')
    return out


def light_block(lines,row,colour):
    """[start, stop) of light `row`: its `cmp w > 0` and block, and the three
    instructions that add the term when they follow the block (lights 1, 2)."""
    starts=[i for i,x in enumerate(lines) if x.strip()==f'cmp u[{row}].w, gt, gt, r15.x']
    if len(starts)!=1 or lines[starts[0]+1].strip()!='ifc cmp.x':raise ValueError(f'Unknown light block {row}')
    start=starts[0];stop=block_end(lines,start+1)+1
    tail=[x.strip() for x in lines[stop:stop+3]]
    if tail==['max r3.x, k.x, r3.x',f'mul r2, u[{colour}], r3.x','add r4, r4, r2']:stop+=3
    return start,stop


def distance_light(lines,row,colour,falloff):
    """Light `row` as the source computes it for position w = 1."""
    start,stop=light_block(lines,row,colour)
    body=specialize(lines[start:stop],{f'cmp u[{row}].w, gt, gt, r15.x':True,
                                       f'cmp u[{row}].w, ge, ge, r0.w':True,
                                       f'cmp u[{row}].w, gt, gt, r0.w':False})
    used=set(re.findall(r'u\[(\d+)\]',' '.join(body)))
    if used!={str(row),str(colour),str(falloff)} or body[-1]!='add r4, r4, r2':
        raise ValueError(f'Unknown distance light {row}: {used}')
    return body


TERM='add r4, r4, r2'


def lights(text):
    """b12: the distance-only lights without their compares; else as the source
    has them. Lights 3 to 6 are a loop both times. Light 1's first compare asks
    for w >= 1 too, in cmp.x. Two blocks that end together cost a NOP (picasso):
    each light adds the term of the one before it, the last one is added after
    the loop, and the clamp of the sum moves in behind both arms. A vertex
    without a normal keeps its ambient, never above 1."""
    lines=text.split('\n')
    first,_=light_block(lines,53,54)
    # The region ends with the `.end` of the normal-length test.
    stop=[i for i,x in enumerate(lines) if x.strip()=='min r4, k.y, r4']
    if len(stop)!=1 or lines[stop[0]-1].strip()!='.end':raise ValueError('Unknown end of the light region')
    clamp=lines.pop(stop[0]);stop=stop[0]-1
    # Exactly the six lights, lights 3-6 under b5: the fast path skips nothing else.
    expected=[];blocks=[]
    for n,(row,colour,_) in enumerate(LIGHTS):
        if n==2:expected.append('ifu b5')
        a,b=light_block(lines,row,colour)
        expected+=instructions(lines[a:b])
        block=lines[a:b];at=[i for i,x in enumerate(block) if x.strip()==TERM]
        if len(at)!=1 or block[at[0]-1].strip()!=f'mul r2, u[{colour}], r3.x':raise ValueError(f'Unknown light block {row}')
        del block[at[0]];blocks.append(block)
    if instructions(lines[first:stop])!=expected+['.end']:raise ValueError('Unknown light region')
    fast=[distance_light(lines,*light)[:-1] for light in LIGHTS]
    one=[i for i,x in enumerate(blocks[0]) if x.strip()=='cmp u[53].w, ge, ge, r0.w']
    if len(one)!=1 or blocks[0][one[0]+1].strip()!='ifc cmp.x' or any(x.strip().startswith('cmp ') for x in blocks[0][1:one[0]]):
        raise ValueError('Unknown first light')
    del blocks[0][one[0]]
    blocks[0][0]=blocks[0][0].replace('gt, gt, r15.x','ge, gt, r12.xyyy')
    blocks[0][1]=blocks[0][1].replace('cmp.x','cmp.y')
    def looped(bodies):
        # The one block the loop runs: every light of it is the same but for its rows.
        rolled=[[re.sub(r'u\[(\d+)\]',lambda m:f'u[aL+{int(m[1])-3*k}]',x) for x in body] for k,body in enumerate(bodies)]
        if any(instructions(x)!=instructions(rolled[0]) for x in rolled):raise ValueError('A light differs from the loop body')
        return rolled[0]
    indent=lines[first][:len(lines[first])-len(lines[first].lstrip())]
    i,j,k=indent+'    ',indent+'        ',indent+'            '
    def arm(one,two,more):
        return one+[i+TERM]+two+[i+'ifu b5',j+'for i0',k+TERM]+more+[j+'.end',i+'.end',i+TERM]
    out=[indent+f'; b{DISTANCE_BIT}: every light is a point with distance attenuation only (w = 1):',
         indent+'; the same arithmetic without the type compares. Lights 3-6 are a loop.',
         indent+f'ifu b{DISTANCE_BIT}']
    out+=arm([i+x for x in fast[0]],[i+x for x in fast[1]],[k+x for x in looped(fast[2:])])+[indent+'.else']
    # A live light of the loop: its block without the test that opens it.
    out+=arm(['    '+x for x in blocks[0]],['    '+x for x in blocks[1]],['    '+x for x in looped([x[2:-1] for x in blocks[2:]])])
    out+=[indent+'.end','    '+clamp]
    return '\n'.join(lines[:first]+out+lines[stop:])


def pose(text):
    """b0 poses the normal by its rows; b13 without them, by the cofactors of
    the position rows a, b, c: (b x c, c x a, a x b) n = (b.r2, -a.r2, a.r3)
    with r2 = c x n and r3 = b x n. They are the inverse transpose times the
    determinant, a factor the normalized normal does not show but for its
    sign (b15). The normal waits in r9 as it is: the lights normalize it into
    r1 and a coordinate made from it reads it later (normals). Without b0 and
    b13 r9 stays unwritten and nothing reads it (u63.w = 1 only with u52.w !=
    0, renderer.cpp)."""
    text=sub(text,'    mov r1, k.xxxx\n','')
    rows=('    ifu b0\n        dp3 r1.x, u[a0.x+24], v1\n        dp3 r1.y, u[a0.x+25], v1\n        dp3 r1.z, u[a0.x+26], v1\n')
    # r0.w = 1 in both arms: a NOP would separate two blocks that end together.
    one='        mov r0.w, k.y\n'
    cross=lambda to,row:(f'            mul {to}.xyz, u[a0.x+{row}].yzxx, v1.zxyy\n'
                         f'            mad {to}.xyz, v1.yzxx, -u[a0.x+{row}].zxyy, {to}\n')
    return sub(text,rows+'    .end\n    mov r0.w, k.y\n',rows.replace('dp3 r1.','dp3 r9.')+one+
        f'    .else\n        ifu b{POSED_BIT}\n            ; No normal rows: the cofactors of the position rows.\n'
        +cross('r2',2)+cross('r3',1)+
        f'            ifu b{TURNED_BIT}\n'
        '                ; Some matrix is mirrored: this vertex\'s, when a.(b x c) < 0.\n'
        '                mov r1.xyz, u[a0.x+2]\n'
        '                mul r12.xyz, u[a0.x+1].yzxx, r1.zxyy\n'
        '                mad r12.xyz, r1.yzxx, -u[a0.x+1].zxyy, r12\n'
        '                dp3 r12.x, u[a0.x+0], r12\n'
        '                cmp r12.x, lt, lt, r15.x\n'
        '                ifc cmp.x\n'
        '                    mov r2, -r2\n'
        '                    mov r3, -r3\n'
        '                .end\n'
        '            .end\n'
        '            dp3 r9.x, u[a0.x+1], r2\n'
        '            dp3 r9.y, -u[a0.x+0], r2\n'
        '            dp3 r9.z, u[a0.x+0], r3\n'
        '        .end\n'+one+'    .end\n')


def normals(text):
    """The posed normal is still in r9 when a coordinate asks for it."""
    text=sub(text,'        dp3 r3.x, r1, r1\n','        dp3 r3.x, r9, r9\n')
    text=sub(text,'            mul r1.xyz, r1, r3.x\n','            mul r1.xyz, r9, r3.x\n')
    return sub(text,'        mov r9.xyz, v1\n        mov r9.w, k.y\n        cmp u[63].w, le, le, r9.w\n        ifc cmp.x\n'
                    '            dp3 r9.x, u[a0.x+24], v1\n            dp3 r9.y, u[a0.x+25], v1\n            dp3 r9.z, u[a0.x+26], v1\n        .end\n',
                    '        mov r9.w, k.y\n        cmp u[63].w, gt, gt, r9.w\n        ifc cmp.x\n            mov r9.xyz, v1\n        .end\n')


def spots(text):
    """Each spot light's two rows from the row number in its w. a0.x is free
    there: the pose and the instanced ambient are done, the fog sets it again."""
    first=text.index(f'cmp u[{LIGHTS[0][0]}].w');last=text.index('        min r4, k.y, r4\n')
    if any(f'u[a0.x+{n}]' in text[first:last] for n in range(96)):raise ValueError('A light reads a relative row')
    for n,(row,_,_) in enumerate(LIGHTS):
        direction=re.compile(rf'^( *)dp3 r12\.y, u\[{12+2*n}\], r11\n',re.M)
        if len(direction.findall(text))!=1:raise ValueError(f'Unknown spot light {row}')
        text=direction.sub(rf'\1mova a0.x, u[{row}].w\n\1dp3 r12.y, u[a0.x+0], r11\n',text)
        text=sub(text,f'dp3 r12.y, u[{13+2*n}], r12\n','dp3 r12.y, u[a0.x+1], r12\n')
    return text


# The four lights of a quad, a lane each (native/light_rows.hpp LightQuad):
# rows 82-84 their positions, 85-87 the directions of their cones times a1,
# 88 a0, 89 and 90 the falloff's k1 and k2 (k0 is 1), 91-93 their colours.
# r11-r13 lead from the vertex to the lights, r14 is the distance squared, r5
# one over the distance. A vertex at a light: 0 x infinity is 0 on the PICA.
QUAD='''add r11, u[82], -r0.xxxx
add r12, u[83], -r0.yyyy
add r13, u[84], -r0.zzzz
mul r14, r11, r11
mad r14, r12, r12, r14
mad r14, r13, r13, r14
mul r3, r11, r1.xxxx
mad r3, r12, r1.yyyy, r3
mad r3, r13, r1.zzzz, r3
mul r2, u[85], r11
mad r2, r12, u[86], r2
mad r2, r13, u[87], r2
rsq r5.x, r14.x
rsq r5.y, r14.y
rsq r5.z, r14.z
rsq r5.w, r14.w
mad r2, r2, r5, u[88]
mul r6, r14, r5
mad r7, r14, u[90], r0.wwww
mad r7, r6, u[89], r7
rcp r7.x, r7.x
rcp r7.y, r7.y
rcp r7.z, r7.z
rcp r7.w, r7.w
max r2, k.xxxx, r2
max r3, k.xxxx, r3
mul r3, r3, r5
mul r3, r3, r2
mul r3, r3, r7
dp4 r2.x, u[91], r3
dp4 r2.y, u[92], r3
dp4 r2.z, u[93], r3'''.split('\n')
# One of the lights that found no lane, without a cone. Two rows each, i0
# steps over them: position and k1, colour and k2.
SINGLE='''add r11.xyz, u[aL+0], -r0
dp3 r14.x, r11, r11
rsq r5.x, r14.x
dp3 r3.x, r11, r1
mul r6.x, r14.x, r5.x
mad r7.x, r14.x, u[aL+1].w, r0.w
mad r7.x, r6.x, u[aL+0].w, r7.x
rcp r7.x, r7.x
max r3.x, k.x, r3.x
mul r3.x, r3.x, r5.x
mul r3.x, r3.x, r7.x
mad r4.xyz, r3.xxxx, u[aL+1], r4'''.split('\n')


# b12: some cone is no line of its cosine (GX's COS2, SHARP, RING1 and RING2),
# or there are five. Rows 85-87 hold the cones' directions as they are, 68 and
# 69 their a1 and a2, and r11 is free again: a0 + (a1 + a2 c) c, c from 0 on.
LINE='mad r2, r2, r5, u[88]'
CURVE='''mul r2, r2, r5
max r2, k.xxxx, r2
mul r11, u[69], r2
add r11, u[68], r11
mad r2, r11, r2, u[88]'''.split('\n')
# A light with no lane there may have a cone, a line: its direction times a1,
# and a0, in a third row.
CONE_SINGLE='''add r11.xyz, u[aL+0], -r0
dp3 r14.x, r11, r11
rsq r5.x, r14.x
dp3 r3.x, r11, r1
dp3 r3.y, u[aL+2], r11
mul r6.x, r14.x, r5.x
mad r7.x, r14.x, u[aL+1].w, r0.w
mad r7.x, r6.x, u[aL+0].w, r7.x
rcp r7.x, r7.x
mul r3.x, r3.x, r5.x
mad r3.y, r3.y, r5.x, u[aL+2].w
max r3.xy, k.xxxx, r3
mul r3.x, r3.x, r3.y
mul r3.x, r3.x, r7.x
mad r4.xyz, r3.xxxx, u[aL+1], r4'''.split('\n')


def quad(text):
    """b14: the lights of a draw four at once (QUAD) and the rest in a loop. All
    four cost 36 instructions, 40 with any kind of cone; one by one each costs 17,
    26 with a cone. b14 comes first and b12 has a meaning in both its arms, so
    that the curved cones cost no other draw a test."""
    lines=text.split('\n')
    first=[i for i,x in enumerate(lines) if x.strip()==f'ifu b{DISTANCE_BIT}']
    if len(first)!=1:raise ValueError('Unknown light region')
    first=first[0];stop=block_end(lines,first)+2;clamp='min r4, k.y, r4'
    if lines[stop-1].strip()!=clamp or QUAD.count(LINE)!=1:raise ValueError('Unknown light region')
    indent=lines[first][:len(lines[first])-len(lines[first].lstrip())];i=indent+'    '
    while lines[first-1].strip().startswith(';'):first-=1 # What it says of itself goes with it.
    def lit(single,quad):
        # The first instruction twice: again no NOP where two blocks end.
        return ['    ifu b5','        for i0']+['            '+x for x in single]+['        .end','        '+quad[0],'    .else','        '+quad[0],'    .end']+['    '+x for x in quad[1:]]
    at=QUAD.index(LINE);curved=QUAD[:at]+CURVE+QUAD[at+1:]
    out=[indent+f'; b{QUAD_BIT}: four lights at once, cones and all, and the others one by one. b{DISTANCE_BIT}',
         indent+'; there: some cone is no line of its cosine, or there are five.',indent+f'ifu b{QUAD_BIT}',i+f'ifu b{DISTANCE_BIT}']
    out+=[i+x for x in lit(CONE_SINGLE,curved)]+[i+'.else']+[i+x for x in lit(SINGLE,QUAD)]+[i+'.end',i+TERM,i+clamp,indent+'.else']
    out+=['    '+x if x.strip() else x for x in lines[first:stop]]+[indent+'.end']
    return '\n'.join(lines[:first]+out+lines[stop:])


# One or two lights without a cone: rows 53 and 55 their positions, 54 and 56
# their colours, 69 k1 and k2 of both (k0 is 1). The second may be black. 18
# instructions; one by one 13 for each and, for one alone, as many for the row
# of the other. The last one stands behind the lit alpha: a NOP would separate
# two blocks that end together.
PAIR='''add r11.xyz, u[53], -r0
add r12.xyz, u[55], -r0
dp3 r14.x, r11, r11
dp3 r14.y, r12, r12
dp3 r3.x, r11, r1
dp3 r3.y, r12, r1
rsq r5.x, r14.x
rsq r5.y, r14.y
mul r6.xy, r14, r5
mad r7.xy, r14.xyyy, u[69].zwww, r0.wwww
mad r7.xy, r6.xyyy, u[69].xyyy, r7
rcp r7.x, r7.x
rcp r7.y, r7.y
mul r3.xy, r3, r5
mul r3.xy, r3, r7
max r3.xy, k.xxxx, r3
mad r4.xyz, r3.xxxx, u[54], r4'''.split('\n')
SECOND='mad r4.xyz, r3.yyyy, u[56], r4'
# Lights 3 to 6 of a draw with a lit alpha: rows as one by one.
MORE='''add r11.xyz, u[aL+82], -r0
dp3 r12.z, r11, r11
rsq r13.x, r12.z
mul r11.xyz, r11, r13.x
dp3 r3.x, r11, r1
mul r12.y, r12.z, r13.x
dp3 r13.y, u[aL+84], r12
rcp r13.y, r13.y
mul r3.x, r3.x, r13.y
max r3.x, k.x, r3.x
mad r4, r3.xxxx, u[aL+83], r4'''.split('\n')


def pair(text):
    """b12 without b14: PAIR. The lit alpha (b6) moves into both arms that have
    one, and there the pair adds up its alphas; the length of the normal is
    bounded instead of tested: r9 is 0 where it has none, and every light then
    gives 0."""
    lines=text.split('\n')
    def find(line,after=0):
        at=[i for i in range(after,len(lines)) if lines[i].strip()==line]
        if not at:raise ValueError(f'Unknown light region: no {line}')
        return at[0]
    def arms(at):
        end=block_end(lines,at);other=[i for i in range(at,end) if lines[i]==lines[at].replace(lines[at].strip(),'.else')]
        if len(other)!=1:raise ValueError('Unknown light region')
        return other[0],end
    clamp='min r4, k.y, r4';alpha=['min r4.w, k.y, r4.w','mul r10.w, r10.w, r4.w']
    first=find('cmp k.w, lt, lt, r3.x');last=block_end(lines,first+1)
    four=find(f'ifu b{QUAD_BIT}',first);four_else,four_end=arms(four)
    one=find(f'ifu b{DISTANCE_BIT}',four_else);one_else,one_end=arms(one)
    source=find('ifu b6',last);stop=block_end(lines,source)+1;start=find('add r4.w, u[68].w, -r0.w')
    head=['cmp k.w, lt, lt, r3.x','ifc cmp.x','rsq r3.x, r3.x','mul r1.xyz, r9, r3.x','mov r12.xy, k.yxxx']
    between=['mul r10.xyz, r10, r4','ifu b6',alpha[1],'.end']
    if start>first or instructions(lines[first:four])!=head or instructions(lines[one_end:last+1])!=['.end',clamp,'.end','.end'] or lines[one_end-1].strip()!=TERM \
       or four_end+1!=last or instructions(lines[last+1:stop])!=between:
        raise ValueError('Unknown light region')
    i=' '*8;j=' '*12;k=' '*16;l=' '*20
    out=[i+x for x in ['; A normal of no length takes no light: r9 is 0 then.','max r3.x, k.w, r3.x',*head[2:4]]]+[x[4:] for x in lines[first+5:four_else+1]]
    out+=[j+f'; b{DISTANCE_BIT}: no light has a cone, the first two at once.',j+f'ifu b{DISTANCE_BIT}']+[k+x for x in PAIR]
    out+=[k+'; GX ALPHA0 lit with the same lights (J3DModel.cpp): source alpha',k+'; times clamp(ambient alpha + sum of light alpha * the same terms).',k+'ifu b6']
    out+=[l+x for x in ['add r4.w, u[68].w, -r0.w','mad r4.w, r3.xxxx, u[54], r4','mad r4.w, r3.yyyy, u[56], r4','ifu b5','    mov r12.x, k.y','    for i0']]
    out+=[l+'        '+x for x in MORE]+[l+'    .end',l+'.end']+[l+x for x in alpha]+[k+'.end',k+SECOND,j+'.else',k+'add r4.w, u[68].w, -r0.w',k+head[4]]
    out+=[x[4:] for x in lines[one_else+1:one_end-1]]+[k+'ifu b6']+[l+x for x in ['add r4.w, r4.w, r2.w',*alpha]]+[k+'.end',k+'add r4.xyz, r4, r2',j+'.end',j+clamp,i+'.end',i+between[0]]
    # What gathered the alpha before both arms, with its comment.
    while lines[start-1].strip().startswith(';'):start-=1
    return '\n'.join(lines[:start]+lines[find('add r4.w, u[68].w, -r0.w')+1:first]+out+lines[stop:])


def tail(text):
    """b7 over the tail; the common path writes the texture outputs at once."""
    head='    ; Texture coordinates wait in r5, r6 and r7 for the single writes below.\n'
    setup=('    mov r5, k.xxyx\n    mov r5.xy, v2\n    mov r6, k.xxxx\n    mov r6.xy, v3\n'
           '    mov r7, k.xxxx\n    mov r7.xy, v4\n')
    start=text.index(head+setup) if text.count(head+setup)==1 else -1
    fog=f'    ifu b{FOG_BIT}\n'
    if start<0 or text.count(fog)!=1:raise ValueError('Unknown texture coordinate tail')
    begin=start+len(head+setup);end=text.index(fog)
    body=text[begin:end].split('\n')
    # Nothing in the tail runs outside the blocks its TAIL compares open.
    seen=[];n=0
    while n<len(body):
        s=body[n].split(';',1)[0].strip()
        if not s:n+=1;continue
        if s not in TAIL or body[n+1].strip()!='ifc cmp.x':raise ValueError(f'Unknown tail instruction: {s}')
        seen.append(s);n=block_end(body,n+1)+1
    if sorted(seen)!=sorted(TAIL):raise ValueError('Unknown tail blocks')
    # The UV inputs whole: 2-component attributes, z = 0 and w = 1 (loader).
    # outtex0.z (texcoord0w) is v2.w = 1 as k.xxyx gave; the other lanes
    # that change are not mapped (texcoord1.st, texcoord2.st, outtex0.w).
    gated=(f'    ; b{TAIL_BIT}: texture generation, projection, warp offset or motion.\n'
           f'    ifu b{TAIL_BIT}\n        mov r5, v2.xyww\n        mov r6, v3\n        mov r7, v4\n'
           +'\n'.join('    '+x if x.strip() else x for x in body).rstrip(' ')
           +'        mov outtex0, r5\n        mov outtex1, r6\n'
           '    .else\n        mov outtex0, v2.xyww\n        mov outtex1, v3\n        mov r7, v4\n    .end\n')
    return text[:start]+head+gated+text[end:]


# GX moves a pixel's fog distance z to z sqrt(1 + (x/k)^2): x from the fog's
# centre in half screens, k read from ten numbers. That took 22 instructions of
# every fogged vertex for 3 % at the edge of the screen. z (1 + c x^2) is within
# .0014 z of it (native/fast_world.hpp fogSpread): at most 1.6 steps of 255 with
# the fog of any palette on the disc. Past the edge the table kept growing, which
# gave a large triangle too much fog in the middle of the screen; here x counts
# as 1 there and behind the camera, and stays finite. Row 70: the root of c times
# x's line in y and w, 0, c.
RADIAL='''dp3 r11.x, u[70], r8.ywww
rcp r11.y, r8.w
mul r11.x, r11.x, r11.y
mul r11.x, r11.x, r11.x
min r11.x, u[70].w, r11.x
mad r15.x, -r0.z, r11.x, -r0.z'''.split('\n')


def fog(text):
    """b8 to b11 with the fog value in r15.x from the start (r15 = 0, 0, 0, 1
    till then: one dp4 scales and moves the distance), so that the output is
    r15 as it is. The curves stay the source's."""
    lines=text.split('\n')
    first=[i for i,x in enumerate(lines) if x.strip()==f'ifu b{FOG_BIT}']
    if len(first)!=1:raise ValueError('Unknown fog')
    first=first[0];stop=block_end(lines,first)+1;body=lines[first+1:stop-1]
    def block(bit):
        at=[i for i,x in enumerate(body) if x.strip()==f'ifu b{bit}'];return at[0],block_end(body,at[0])+1
    (a,b),(c,d),(e,f)=map(block,(9,10,11))
    if instructions(body[:a])!=['mul r13.w, u[67].z, -r0.z'] or instructions(body[b:c])!=['add r13.w, u[67].w, r13.w'] or d!=e or f!=len(body) \
       or instructions(body[a:b])[-3]!='mul r13.w, r13.w, r11.x' \
       or instructions(body[e:f])!=['ifu b11','max r13.w, k.x, r13.w','min r10.w, k.y, r13.w','.else','mov r7.x, r13.w','mov r7.y, k.x','.end']:
        raise ValueError('Unknown fog')
    curve=[x.replace('r15.x','r15.y').replace('r13.w','r15.x') for x in body[c:d]];i=' '*8;j=' '*12
    out=[lines[first],i+'ifu b9']+[j+x for x in RADIAL]+[i+'.else',j+'mov r15.x, -r0.z',i+'.end',i+'dp4 r15.x, u[67].zzzw, r15']+curve
    out+=[i+'ifu b11',j+'max r15.x, k.x, r15.x',j+'min r10.w, k.y, r15.x',j+'mov r15.xy, r7',i+'.end',i+'mov outtex2, r15','    .else',i+'mov outtex2, r7','    .end']
    return sub('\n'.join(lines[:first]+out+lines[stop:]),'    mov r15, k.xxxx\n','    mov r15, k.xxxy\n')


def fog_table(text):
    """The control of A/B "fogtable": radial fog by GX's ten numbers, exact."""
    # The table row in place (a0.x unchanged in between).
    text=sub(text,'                mov r12, u[a0.x+71]\n                add r11.w, r11.y, -r11.z\n'
                  '                mul r12.y, r12.y, r11.w\n                add r12.x, r12.x, r12.y\n',
                  '                add r11.w, r11.y, -r11.z\n                mul r12.y, u[a0.x+71].y, r11.w\n'
                  '                add r12.x, u[a0.x+71].x, r12.y\n')
    # outtex2 where fog ends: r7, or (fog, 0) from r15 = (0, 0, 0, 0) for the
    # fog factor in texcoord2.s.
    return sub(text,'        ifu b11\n            max r13.w, k.x, r13.w\n            min r10.w, k.y, r13.w\n'
                    '        .else\n            mov r7.x, r13.w\n            mov r7.y, k.x\n        .end\n    .end\n',
                    '        ifu b11\n            max r13.w, k.x, r13.w\n            min r10.w, k.y, r13.w\n            mov outtex2, r7\n'
                    '        .else\n            mov r15.x, r13.w\n            mov outtex2, r15\n        .end\n'
                    '    .else\n        mov outtex2, r7\n    .end\n')


def fast(text,table=False,each=False):
    if any(s.startswith(('.bool','.int','ifu ','for ','call','jmp','break')) for s in instructions(text.split('\n'))):
        raise ValueError('Already uses bool, loop or call flow')
    # Position: dp4 with v0 (3 components, w = 1 from the loader).
    text=sub(text,'    mov r14.xyz, v0\n    mov r14.w, k.y\n    mova a0.x, v6.x\n','    mova a0.x, v6.x\n')
    for n,lane in enumerate('xyz'):text=sub(text,f'dp4 r0.{lane}, u[a0.x+{n}], r14',f'dp4 r0.{lane}, u[a0.x+{n}], v0')
    # r12.x = 1 before the lights, once (no light writes r12.x).
    text=sub(text,'mov r12.x, k.y\n','',6)
    lit=text.split('            rsq r3.x, r3.x\n',1)[1].split('        min r4, k.y, r4\n',1)[0]
    if any(writes(s,'r12','x') for s in instructions(lit.split('\n'))):raise ValueError('A light writes r12.x')
    text=sub(text,'            rsq r3.x, r3.x\n            mul r1.xyz, r1, r3.x\n',
                  '            rsq r3.x, r3.x\n            mul r1.xyz, r1, r3.x\n            mov r12.xy, k.yxxx\n')
    # u68.w - 1 with r0.w = 1 (set above).
    text=sub(text,'        mov r4.w, u[68].w\n        add r4.w, -k.y, r4.w\n','        add r4.w, u[68].w, -r0.w\n')
    # Bool uniforms for the draw-constant compares.
    for bit,compare,_ in FLAGS:
        pattern=re.compile(r'^( *)'+re.escape(compare)+r'\n\1ifc cmp\.x\n',re.M)
        if len(pattern.findall(text))!=1:raise ValueError(f'Unknown world program at {compare}')
        text=pattern.sub(lambda m:f'{m[1]}ifu b{bit}\n',text)
    text=tail(normals(pose(text)))
    before=text.split('    mov r15, k.xxxx\n',1)[1]
    if any(writes(s,'r15',lane) for s in instructions(before.split('\n')) for lane in 'xyzw'):raise ValueError('r15 is written')
    text=(fog_table if table else fog)(text)
    text=sub(text,'    mov outtex0, r5\n    mov outtex1, r6\n    mov outtex2, r7\n    end\n','    end\n')
    text=spots(text)
    # Every remaining ifc reads the compare right before it.
    prior=None
    for s in instructions(text.split('.proc main',1)[1].split('\n')):
        if s.startswith('ifc ') and not (prior or '').startswith('cmp '):raise ValueError('An ifc lost its compare')
        prior=s
    text=quad(lights(text))
    if not each:text=pair(text)
    note=('; Fast form (Tools/3ds/fast_world.py): bool uniforms b0-b15 and loop i0 from the\n'
          '; renderer (native/fast_world.hpp); outputs identical to the compact program,\n'
          f'; {"radial fog by the table too" if table else "radial fog within .0014 of its distance"}{"" if each else ", two lights at once but for the last bits"}.\n'
          '; Without normal rows (b13) u24..47 hold position matrices 9 to 16.\n')
    return note+text


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('source',type=Path)
    p.add_argument('output',type=Path)
    args=p.parse_args()
    # The build names the output after the probe (CMakeLists.txt dusk_probe_program).
    args.output.write_text(fast(args.source.read_text(),table=args.output.name.startswith('native_fogtable_'),each=args.output.name.startswith('native_eachlight_')))
