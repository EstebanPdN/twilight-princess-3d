"""The fast rigid world program against the compact one it replaces (slot 8).

Both programs run in the host float32 interpreter (test_native_shader.py) on
the same vertex, uniform rows and leftover temporaries; the fast one takes
its bool and loop uniforms from a mirror of native/fast_world.hpp flags(),
whose compare table is read from that header. Every mapped output must be
bit-identical, but for radial fog, which stays near GX's formula, and for the
last bits of what a pair of lights gives; the controls of A/B "fogtable" and
"eachlight" have the bits of the one, of the other and, both in one program,
of all. The fast one alone also poses normals without normal rows and reads a
spot light's rows where its w says: the first against exact inverse
transposes, the second bit for bit against the fixed rows. It alone takes four
lights at once: test_light_rows.py has that, and the pair, against GX's
formula. Also: the output rule (each output component written once on every
path), the static size (at most 512 instructions) and, when picasso is
installed, the assembled checks of the build (check_pica_shader.py).

Run: python3 -m unittest test_fast_world   (from Tools/3ds)
 or: python3 test_fast_world.py <diagnostic build dir>   (also checks the
     program that build generated, assembled and embedded)
"""
from pathlib import Path
import math
import os
import random
import re
import shutil
import struct
import subprocess
import tempfile
import unittest

from compact_rigid import compact
from fast_world import fast, FLAGS, TAIL, TAIL_BIT, DISTANCE_BIT, POSED_BIT, QUAD_BIT, TURNED_BIT, instructions
from point_program import points
from test_native_shader import execute, binary_abi
import check_pica_shader
import pica_vertex_interp

ROOT=Path(__file__).resolve().parents[2]
BUILD=None  # a diagnostic build directory (see the docstring)
NATIVE=ROOT/'Source/platforms/3ds/native'
MAPPED={'outpos':'xyzw','outcolor':'xyzw','outtex0':'xyz','outtex1':'xy','outtex2':'xy'}
OUTPUTS=('outpos','outcolor','outtex0','outtex1','outtex2')
AXIS='xyzw'


def f32(x):return struct.unpack('<f',struct.pack('<f',x))[0]
def bits(x):return struct.pack('<f',x)
def float24(x):
    """The console's floats: 16 bits of mantissa."""
    if not x or math.isinf(x) or math.isnan(x):return x
    m,e=math.frexp(x);return math.ldexp(round(m*(1<<17)),e-17)


def slot8():
    """native_short_rigid_projective.v.pica as the build generates it."""
    return compact(points((NATIVE/'scene_rigid_projective.v.pica').read_text()))


# --- The mirror of native/fast_world.hpp -----------------------------------
def table():
    text=(NATIVE/'fast_world.hpp').read_text()
    body=text.split('inline constexpr Line lines[]{',1)[1].split('};',1)[0]
    body='\n'.join(x.split('//',1)[0] for x in body.splitlines())
    rows=re.findall(r'\{(\d+),(\d+),(\d+),(ne|gt|ge|lt),(-?\d+(?:\.\d*)?)f,(always|\d+)\}',body)
    if not rows or len(rows)!=body.count('{'):raise AssertionError('Unreadable fast_world.hpp table')
    named=list(map(int,re.search(r'inline constexpr unsigned tailBit=(\d+),distanceBit=(\d+),posedBit=(\d+),quadBit=(\d+),turnedBit=(\d+);',text).groups()))
    lights=[int(x) for x in re.search(r'lightRows\[6\]\{([\d,]+)\}',text)[1].split(',')]
    return [(int(b),int(r),int(l),t,float(ref),None if g=='always' else int(g)) for b,r,l,t,ref,g in rows],named,lights


LINES,NAMED_CPP,LIGHT_ROWS=table()
TAIL_CPP,DISTANCE_CPP,POSED_CPP,QUAD_CPP,TURNED_CPP=NAMED_CPP
TESTS={'ne':lambda a,b:a!=b,'gt':lambda a,b:a>b,'ge':lambda a,b:a>=b,'lt':lambda a,b:a<b}


def flags(rows,motion,form='rows',quad=None,pair=True):
    """fast_world::flags: (16 bools, i0 as (x, y, z) or None when unread).
    quad: the lights come as one: (how many are left over, their row, step, any cone).
    pair: the first two do (paired); the program of each on its own takes True."""
    bits=0
    for bit,row,lane,test,reference,gate in LINES:
        if gate is not None and not bits>>gate&1:continue
        if TESTS[test](rows[row][lane],reference):bits|=1<<bit
    if form!='rows' and bits&1:bits=bits&~1|1<<POSED_CPP|(1<<TURNED_CPP if form=='mirrored' else 0)
    if motion:bits|=1<<TAIL_CPP
    if quad and bits>>1&1:
        bits=bits&~(1<<5|1<<6)|1<<QUAD_CPP|(1<<5 if quad[0] else 0)|(1<<DISTANCE_CPP if quad[3] else 0)
        return [bool(bits>>i&1) for i in range(16)],(quad[0]-1,*quad[1:3]) if quad[0] else None
    loop=None
    if bits>>1&1:
        n=0
        while bits>>5&1 and n<4 and rows[LIGHT_ROWS[2+n]][3]>0.:n+=1
        if n:loop=(n-1,0,3)
        else:bits&=~(1<<5)
        if pair and all(rows[x][3]==1. for x in LIGHT_ROWS[:2+n]):bits|=1<<DISTANCE_CPP
    return [bool(bits>>i&1) for i in range(16)],loop


def compare_text(row,lane,test,reference):
    rhs={0.:'r15.x',1.:'r0.w',-1.:'-r0.w'}[reference]
    return f'cmp u[{row}].{AXIS[lane]}, {test}, {test}, {rhs}'


# --- Draws as Renderer::emit writes them (renderer.cpp), and edge values ---
# w of a position row; a spot's is the number of its direction row (12 + 2 n).
LIGHT={'dist':1.,'unit':.5}
FALLOFF_ROWS=(68,69,84,87,90,93)


def emit_rows(g,*,lit=False,points=(),fog=None,units=(),projective=None,material=False,alpha_lit=False,
              fog_alpha=False,overlay=False,curve=False,ambient=None):
    u=[[0.]*4 for _ in range(95)]
    for n in range(24):
        u[n]=[g.uniform(-1,1) for _ in range(4)]
        u[24+n]=[g.uniform(-1,1) for _ in range(3)]+[g.uniform(0,1)]
    for n in range(4):u[48+n]=[g.uniform(-1,1) for _ in range(4)]
    u[51]=[g.uniform(-.1,.1),g.uniform(-.1,.1),g.uniform(-.1,.1),5.]
    normals=any(x=='normal' for x in units) or projective=='normal'
    count=len(points)
    u[52]=[.2,.2,.2,(2. if count>2 else 1.) if lit else (-1. if normals else 0.)]
    alpha_row=1.+g.randrange(256)/255 if alpha_lit else 0.
    def light(n,position,colour,falloff):
        kind=points[n]
        u[position]=[g.uniform(-5,5) for _ in range(3)]+[LIGHT.get(kind,12.+2*n)]
        u[colour]=[g.uniform(0,.5) for _ in range(3)]+[g.uniform(0,.5) if alpha_lit else 0.]
        u[falloff]=[1.,g.uniform(0,.1),g.uniform(0,.05),0.] if kind!='unit' else [1.,0.,0.,0.]
        if kind=='spot':u[12+2*n]=[0.,0.,1.,0.];u[13+2*n]=[g.uniform(-1,1),g.uniform(-2,0),g.uniform(1,3),0.]
    if lit and not count:u[68]=[0.,0.,0.,alpha_row]
    for n in range(2):
        if lit and n<count:light(n,53+2*n,54+2*n,68+n)
        elif lit:
            # The game has no directional lights: rows of a black one.
            if count and g.random()<.7:u[53+2*n]=u[54+2*n]=[0.]*4;continue
            d=[g.uniform(-1,1) for _ in range(3)];length=math.sqrt(sum(x*x for x in d))
            u[53+2*n]=[x/length for x in d]+[0.];u[54+2*n]=[g.uniform(0,.5) for _ in range(3)]+[0.]
    if lit and count:u[68][3]=alpha_row
    if count>2:
        for n in range(2,6):
            row=82+3*(n-2)
            if n>=count:u[row]=[0.]*4
            else:light(n,row,row+1,row+2)
    enabled=[0.]*4
    for i,kind in enumerate(units):
        if kind in('normal','own'):
            u[57+2*i]=[.5,0.,0.,.5];u[58+2*i]=[0.,.5,0.,.5];enabled[i]=2.;enabled[3]=2. if kind=='own' else 1.
        else:
            u[57+2*i]=[1.,g.uniform(-.5,.5),.25,{'uv0':0.,'uv1':1.,'uv2':2.,'color':4.}[kind]];u[58+2*i]=[0.,1.,.5,0.];enabled[i]=1.
    if projective in('normal','own'):enabled[3]=2. if projective=='own' else 1.
    for i in range(len(units),3):u[57+2*i]=[1.,0.,0.,float(i)];u[58+2*i]=[0.,1.,0.,0.]
    u[63]=enabled
    channel=[-1.]*4
    if material:channel=[g.randrange(256)/255 for _ in range(4)]
    if ambient=='palette':channel[0]=-2.
    if ambient=='vertex':channel[0]=channel[1]=-2.
    if fog_alpha:channel[3]=2.
    u[81]=channel
    if projective:
        for n in range(3):u[64+n]=[g.uniform(-1,1) for _ in range(4)]
    span,origin=(1.,0.) if fog_alpha else (.875,.0625)
    if fog:
        u[94]=[8. if curve else 0.,float(g.random()<.5),float(g.random()<.5),0.]
        if fog=='radial':
            u[70]=[-1.,-32/608,9.,1.]
            radii=[(260+10*max(0,k-1))/64 for k in range(10)]
            for i in range(10):u[71+i]=[radii[i],radii[min(9,i+1)]-radii[i],span,origin]
        else:
            u[70]=[0.]*4
            if curve:u[71]=[0.,0.,span,origin]
    else:u[94]=[0.]*4
    scale=(1. if curve else span)/g.uniform(50,5000) if fog else 0.
    source={'posed':1.,'normal':2.,'own':2.,'object':0.,None:0.}[projective]
    effects=[source,1. if projective else 0.,scale,((0. if curve else origin)-g.uniform(0,10)*scale) if fog else 0.]
    u[67]=[effects[0],effects[1],0.,0.] if overlay else effects
    return [[f32(x) for x in r] for r in u],effects


def adjustment(k,x):
    """GX's fog range: what a pixel's distance is multiplied by, x from the fog's
    centre in half screens, k the ten numbers (the Mac build, command_processor.cpp)."""
    at=min(9.,max(0.,9-9*abs(x)));n=int(at);far=k[n]+(at-n)*(k[min(9,n+1)]-k[n])
    return math.sqrt(1+(x/far)**2)


def spread(k):
    """fast_world::fogSpread: the c of 1 + c x^2."""
    return .8*(adjustment(k,1.)-1+adjustment(k,.5)-1)


def closed(u):
    """The rows the fast program gets: radial fog in row 70, and nothing it may read in the ten after it but the ends of a curve."""
    if not u[70][3]>0:return u
    c=spread([r[0] for r in u[71:81]]);root=math.sqrt(c);u=[list(r) for r in u];nan=float('nan')
    u[70]=[f32(root*u[70][0]),f32(root*u[70][1]),0.,f32(c)];u[71:81]=[[nan,nan]+u[71][2:]]+[[nan]*4]*9
    return u


def paired(u):
    """(rows, True) with one or two lights without a cone as a pair, up to six with
    a lit alpha (Renderer::emit); (u, False) where they stay one by one."""
    live=[0,1]
    if u[52][3]>1:
        while len(live)<6 and u[LIGHT_ROWS[len(live)]][3]>0:live.append(len(live))
    kinds=[u[LIGHT_ROWS[n]][3] for n in live];alone=kinds[1]==0 and not any(u[56])
    if u[52][3]<=0 or any(k not in (.5,1.) for n,k in enumerate(kinds) if not(n==1 and alone)) or len(live)>2 and u[68][3]<=0:return u,False
    k=[[1.,0.,0.] if kinds[n]!=1 else u[FALLOFF_ROWS[n]][:3] for n in live]
    if k[0][0]!=1 or k[1][0]!=1:return u,False
    u=[list(r) for r in u]
    for n in live:
        u[LIGHT_ROWS[n]][3]=1.
        if n>1:u[FALLOFF_ROWS[n]][:3]=k[n]
    u[69]=[k[0][1],k[1][1],k[0][2],k[1][2]];u[68][:3]=[float('nan')]*3
    return u,True


def sent(u,motion=False,form='rows',quad=None,table=False,each=False):
    """What a program of the fast ones gets for the rows of the compact one: (rows, bools, i0)."""
    pair=True
    if not table:u=closed(u)
    if not each:u,pair=(u,False) if quad else paired(u)
    b,loop=flags(u,motion,form,quad,pair);return u,b,loop or (0,0,0)


def overlay_pass(u,effects):
    """The second draw of an overlay-fog draw (renderer.cpp, secondFog)."""
    u=[list(r) for r in u];u[52]=[0.]*4;u[63]=[0.]*4;u[67]=[0.,0.,f32(effects[2]),f32(effects[3])]
    return u


EDGES={(52,3):[-1.,-0.,0.,.5,1.,1.5,2.,3.],(81,0):[-3.,-2.,-1.,-.5,-0.,0.,.5,1.,2.],(81,1):[-3.,-2.,-1.,0.,1.],
       (81,3):[-2.,-1.,-0.,0.,.5,1.,1.5,2.],(68,3):[-1.,0.,.5,1.,1.25],(63,0):[0.,.5,1.,2.,-1.],(63,1):[0.,1.,2.],
       (63,2):[0.,1.,2.],(63,3):[0.,1.,-1.,2.],(67,0):[0.,1.,2.,.5],(67,1):[0.,1.,-1.],(67,2):[0.,.001,-.001],
       (70,3):[0.,1.,-1.],(94,0):[0.,8.,-1.],(94,1):[0.,1.],(94,2):[0.,1.],(94,3):[0.,1.,2.,3.,1.5,-1.]}
# None: the spot's row number, the only value above 1 the renderer writes.
LIGHT_EDGES=[-1.,0.,.5,1.,1.,1.,None,None,.999]


def fuzz(g,u):
    """Edge values in the compared lanes, light types in every order; of lights
    3 to 6 the live ones first, as the renderer writes them."""
    u=[list(r) for r in u]
    for (row,lane),values in EDGES.items():
        if g.random()<.35:u[row][lane]=g.choice(values)
    if g.random()<.6:
        for n,row in enumerate(LIGHT_ROWS):
            if g.random()<.5:
                w=g.choice(LIGHT_EDGES);u[row][3]=12.+2*n if w is None else w
    for before,row in zip(LIGHT_ROWS[2:],LIGHT_ROWS[3:]):
        if not u[before][3]>0:u[row][3]=min(u[row][3],0.)
    # What reads the normal in r9 names it in u63.w, and the posed one always
    # comes with a posed normal (renderer.cpp).
    if not u[63][3]>0 and (max(u[63][:3])>1 or u[67][0]>1):u[63][3]=1.
    if u[63][3]>0 and u[52][3]==0:u[52][3]=-1.
    for row in (68,69,84,87,90,93):u[row][:3]=[1.,.04,.02]
    # A radial distance reads its table: give it one (the reciprocal of a
    # zero radius has no host value).
    if u[70][3]>0:
        u[70][:3]=[-1.,-32/608,9.]
        radii=[(260+10*max(0,k-1))/64 for k in range(10)]
        for i in range(10):u[71+i][:2]=[radii[i],radii[min(9,i+1)]-radii[i]]
    return [[f32(x) for x in r] for r in u]


def vertex(g,motion=False):
    v=[[g.uniform(-4,4) for _ in range(3)]+[1.],                  # 3 components: w = 1 (loader)
       [g.uniform(-1,1) for _ in range(3)]+[1.],
       [g.uniform(-2,2),g.uniform(-2,2),0.,1.],                    # 2 components: z = 0, w = 1
       [g.uniform(-2,2),g.uniform(-2,2),0.,1.],
       [g.uniform(-2,2),g.uniform(-2,2),0.,1.],
       [float(g.randrange(256)) for _ in range(4)],
       [float(3*g.randrange(4)) for _ in range(4)],
       [255.,0.,0.,0.]]
    if motion:v[7]=[255.,float(g.randrange(256)),float(g.randrange(256)),float(g.choice((0,64,128,255)))]
    if g.random()<.05:v[1]=[0.,0.,0.,1.]                          # a degenerate normal
    return [[f32(x) for x in r] for r in v]


def temporaries(g):
    """What the vertex unit's registers hold from the vertex before."""
    return [[f32(g.uniform(-1e3,1e3)) for _ in range(4)] for _ in range(16)]


def configurations():
    """(label, rows, motion) over the draws Renderer::emit writes, then fuzzed."""
    g=random.Random(20261220)
    kinds=('dist','unit','spot')
    for lit in (False,True):
        for n in range(7) if lit else (0,):
            for combo in ([(k,)*n for k in kinds] if n else [()]):
                for fog in (None,'linear','radial'):
                    for curve in (False,True) if fog else (False,):
                        u,e=emit_rows(g,lit=lit,points=combo,fog=fog,curve=curve)
                        yield f'lit={lit} {combo} fog={fog} curve={curve}',u,False
    for i in range(400):
        n=g.randrange(7);lit=g.random()<.85;motion=not lit and g.random()<.15
        mixed=[g.choice(kinds) if g.random()<.3 else 'dist' for _ in range(n)]
        cfg=dict(lit=lit,points=mixed if lit else (),fog=g.choice((None,'linear','radial')),
                 units=g.choice(([],[],['uv0'],['uv1','uv0'],['normal'],['color'],['uv0','uv1','uv2'],['uv2','normal'],['own'],['uv1','own'])),
                 projective=g.choice((None,None,None,'posed','normal','object')),material=g.random()<.2,
                 alpha_lit=lit and g.random()<.2,fog_alpha=g.random()<.2,curve=g.random()<.3,overlay=g.random()<.1,
                 ambient=g.choice((None,None,None,'palette','vertex')) if lit else None)
        u,e=emit_rows(g,**cfg)
        yield f'random {i} {cfg}',u,motion
        if cfg['fog'] and cfg['overlay']:yield f'random {i} overlay pass',overlay_pass(u,e),motion
    for i in range(1500):
        u,_=emit_rows(g,lit=g.random()<.8,points=[g.choice(kinds) for _ in range(g.randrange(7))],fog=g.choice((None,'linear','radial')),
                      units=g.choice(([],['uv0'],['normal'],['own'])),curve=g.random()<.3)
        yield f'fuzz {i}',fuzz(g,u),g.random()<.1


def run(source,v,u,t,**kw):
    stats={}
    return execute(source,v,[list(r) for r in u],temporaries=t,stats=stats,**kw),stats['executed']


# The game's normal rows carry some scale: the program must not depend on it.
DETERMINANT_SCALE=.37


def cofactor(m):
    a,b,c=m
    cross=lambda p,q:[p[1]*q[2]-p[2]*q[1],p[2]*q[0]-p[0]*q[2],p[0]*q[1]-p[1]*q[0]]
    return [cross(b,c),cross(c,a),cross(a,b)]


def determinant(m):return sum(x*y for x,y in zip(m[0],cofactor(m)[0]))


def mapped(regs):return {k:[bits(regs[k][AXIS.index(c)]) for c in m] for k,m in MAPPED.items()}


# --- The output rule on the source: each output component once on every path
def output_rule(source):
    """[(output, component, 'unwritten'|'twice')] over every path to `end`."""
    body=instructions(source.split('.proc main',1)[1].split('\n'))
    findings=[]
    def merge(a,b):
        return {k:(a[k][0]&b[k][0],a[k][1]|b[k][1],a[k][2]|b[k][2]) for k in a}
    def walk(i,state,repeated):
        """Run straight from i until the enclosing block's end; return (index, state)."""
        while i<len(body):
            s=body[i]
            if s in ('.end','.else') or s=='end':return i,state
            op,_,args=s.partition(' ')
            if op in ('ifc','ifu'):
                j,a=walk(i+1,dict(state),repeated)
                if body[j]=='.else':
                    k,b=walk(j+1,dict(state),repeated)
                else:k,b=j,dict(state)
                assert body[k]=='.end',s
                state=merge(a,b);i=k+1;continue
            if op=='for':
                j,state=walk(i+1,state,True)
                assert body[j]=='.end';i=j+1;continue
            name,_,mask=args.split(',',1)[0].strip().partition('.')
            if name in state and op!='cmp':
                every,some,twice=state[name];m=set(mask or AXIS)
                twice|=some&m
                if repeated:twice|=m
                state[name]=(every|m,some|m,twice)
            i+=1
        return i,state
    i,state=walk(0,{k:(set(),set(),set()) for k in OUTPUTS},False)
    assert body[i]=='end'
    for k,(every,_,twice) in state.items():
        findings+=[(k,c,'unwritten') for c in AXIS if c not in every]+[(k,c,'twice') for c in sorted(twice)]
    return findings


def static_size(source):
    """Instructions as picasso emits them (a NOP where two blocks end together)."""
    body=instructions(source.split('.proc main',1)[1].split('\n'))
    n=0
    for i,s in enumerate(body):
        if s in ('.end','.else') and i+1<len(body) and body[i+1] in ('.end','.else'):n+=1
        if not s.startswith('.'):n+=1
    return n


def picasso():
    sdk=Path(os.environ.get('DEVKITPRO',Path.home()/'devkitpro'))
    found=shutil.which('picasso') or (sdk/'tools/bin/picasso')
    return Path(found) if Path(found).is_file() else None


class FastWorld(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.original=slot8();cls.candidate=fast(cls.original)
        cls.controls={(table,each):fast(cls.original,table=table,each=each) for table,each in ((True,False),(False,True),(True,True))}

    def test_table_matches_the_generator(self):
        """The C++ table names exactly the compares the generator replaced."""
        cpp={}
        for bit,row,lane,test,reference,gate in LINES:
            if bit!=TAIL_CPP:cpp.setdefault(bit,[]).append((compare_text(row,lane,test,reference),gate))
        self.assertEqual(cpp,{bit:[(compare,gate)] for bit,compare,gate in FLAGS})
        tail=sorted(compare_text(row,lane,test,reference) for bit,row,lane,test,reference,_ in LINES if bit==TAIL_CPP)
        self.assertEqual(tail+['cmp v7.w, gt, gt, r15.x'],sorted(TAIL))
        self.assertEqual(NAMED_CPP,[TAIL_BIT,DISTANCE_BIT,POSED_BIT,QUAD_BIT,TURNED_BIT])
        self.assertEqual(LIGHT_ROWS,[53,55,82,85,88,91])
        used={int(x) for x in re.findall(r'ifu b(\d+)',self.candidate)}
        self.assertEqual(used,set(range(16)))
        self.assertEqual(re.findall(r'for (i\d)',self.candidate),['i0']*4)

    def test_outputs_identical(self):
        g=random.Random(77);cases=radial=pairs=0;branches=set();loops=set();worst=0.
        programs={(False,False):self.candidate}|self.controls
        for label,u,motion in configurations():
            for trial in range(2):
                v=vertex(g,motion);t=temporaries(g);a,_=run(self.original,v,u,t);cases+=1
                for (table,each),program in programs.items():
                    rows,b,loop=sent(u,motion,table=table,each=each);c,_=run(program,v,rows,t,bools=b,ints=[loop])
                    want={k:[*x] for k,x in a.items()};pair=not each and b[1] and b[12]
                    if (table,each)==(False,False):branches.add(tuple(b[:13]));loops.add(loop if b[1] and b[5] else None);pairs+=pair;radial+=b[8] and b[9]
                    # Radial fog has other bits (test_radial_fog): the alpha or texcoord2.s.
                    if not table and b[8] and b[9]:
                        name,lane=('outcolor',3) if b[11] else ('outtex2',0);want[name][lane]=c[name][lane]
                    # So has a pair, and a coordinate made of the colour: the same sums in another order.
                    if pair:
                        for name in ('outcolor','outtex0','outtex1','outtex2'):
                            for lane in map(AXIS.index,MAPPED[name]):
                                x,y=want[name][lane],c[name][lane];off=abs(x-y)/max(1.,abs(x))
                                if off<4e-6:worst=max(worst,off);want[name][lane]=y
                    self.assertEqual(mapped(want),mapped(c),f'{label} trial {trial} table {table} each {each} bools {b[:13]} loop {loop}\n'
                                     +'\n'.join(f'{k}: {want[k]} / {c[k]}' for k in MAPPED))
        # Every loop count and both sides of every bit were exercised.
        self.assertEqual({x for x in loops if x},{(n,0,3) for n in range(4)})
        for bit in range(13):self.assertEqual({x[bit] for x in branches},{False,True},bit)
        self.assertGreater(pairs,300)
        print(f'\nfast world: {cases} draws bit-identical in every mapped output, {radial} but for the radial fog, {pairs} with a pair of lights within {worst:.1g}; '
              f'{len(branches)} bool words, three controls')

    def test_radial_fog(self):
        """The fog of a distance that bends towards the edges of the screen: between
        the values of GX's formula for a distance .0014 shorter and longer (with
        every curve, in the alpha too), and for a vertex outside the screen or
        behind the camera no more than at the edge."""
        g=random.Random(70);worst=0.;inside=outside=0;kinds=set();wrong=0
        for case in range(3000):
            curve,alpha=g.random()<.4,g.random()<.3
            u,_=emit_rows(g,lit=g.random()<.3,points=('dist',)*g.randrange(3),fog='radial',curve=curve,fog_alpha=alpha)
            # A camera: x and y of the screen from -1.3 to 1.3, w the distance.
            for n in range(3):u[n]=[float(n==c) for c in range(4)]
            u[48:52]=[[1.,0.,0.,0.],[0.,1.,0.,0.],[0.,0.,0.,0.],[0.,0.,-1.,0.]]
            view=g.uniform(320,640);centre=g.uniform(280,360);u[70][:2]=[f32(-640/view),f32((640-2*centre)/view)]
            v=vertex(g);z=g.uniform(1,40) if case%9 else -g.uniform(1,40);v[6]=[0.]*4
            v[0]=[f32(g.uniform(-1.3,1.3)*z),f32(g.uniform(-1.3,1.3)*z),f32(-z),1.];u[67][2]=f32(g.uniform(.2,1.)/40);u[67][3]=f32(g.uniform(-.2,.2))
            rows,b,loop=sent(u);ran=dict(bools=b,ints=[loop]);self.assertTrue(b[8] and b[9]);kinds.add((b[10],b[11]))
            name,lane=('outcolor',3) if alpha else ('outtex2',0)
            found=run(self.candidate,v,rows,temporaries(g),**ran)[0][name][lane]
            x=u[70][0]*v[0][1]/z+u[70][1];turn=adjustment([r[0] for r in u[71:81]],x)
            def exact(factor):
                flat=[list(r) for r in u];flat[70]=[0.]*4;flat[67][2]*=factor;flat,bits,_=sent(flat);self.assertFalse(bits[9])
                return run(self.candidate,v,flat,None,bools=bits,ints=[loop])[0][name][lane]
            if abs(x)<=1 and z>0:
                low,high=sorted((exact(turn-.0014),exact(turn+.0014)));self.assertTrue(low-2e-7<=found<=high+2e-7,(case,x,low,found,high));inside+=1
                if not curve and not alpha:worst=max(worst,abs(found-exact(turn))/(z*u[67][2]))
                wrong+=not low-2e-7<=exact(1.)<=high+2e-7
            else:
                low,high=sorted((exact(1.),exact(1.0287)));self.assertTrue(low-2e-7<=found<=high+2e-7,(case,x,z,low,found,high));outside+=1
        self.assertEqual(kinds,{(a,b) for a in (False,True) for b in (False,True)});self.assertGreater(wrong,inside//3)
        print(f'\nfast world: radial fog of {inside} vertices within {worst:.5f} of the distance of GX\'s formula, {outside} outside the screen or behind the camera no thicker than at its edge')

    def test_posed_normals(self):
        """Without normal rows: the picture of the exact inverse transpose, on
        skewed, scaled and mirrored matrices, each vertex on its own side."""
        g=random.Random(31);worst=0.;turned=0;missed=0;draws=0
        def matrix():
            while True:
                # Joint scales from .05 to 3 along each axis, then a rotation-like mix.
                m=[[g.uniform(-1,1) for _ in range(3)] for _ in range(3)];s=[g.choice((.05,.4,1.,1.,1.,3.)) for _ in range(3)]
                m=[[m[r][c]*s[c] for c in range(3)] for r in range(3)]
                d=determinant(m)
                if abs(d)>.05*s[0]*s[1]*s[2]:return m,d
        for case in range(700):
            count=g.randrange(1,17);matrices=[matrix() for _ in range(count)];form='mirrored' if any(d<0 for _,d in matrices) else 'posed'
            u,_=emit_rows(g,lit=True,points=g.choice(((),('dist',),('unit','dist'),('dist',)*4)),units=g.choice(([],['own'],['uv0'])),
                          projective=g.choice((None,None,'own')))
            for row in LIGHT_ROWS:u[row][:3]=[x*3 for x in u[row][:3]] if u[row][3] else u[row][:3]
            rows=[list(r) for r in u]
            for k,(m,d) in enumerate(matrices):
                shift=[g.uniform(-3,3) for _ in range(3)]
                for r in range(3):u[3*k+r]=[f32(x) for x in m[r]+[shift[r]]]
            bone=g.randrange(count);m,d=matrices[bone]
            v=vertex(g);v[6]=[float(3*bone)]*4
            if v[1][:3]==[0.]*3:v[1]=[0.,0.,1.,1.]
            # The reference: the same position through matrix 0, its exact inverse transpose as normal rows.
            for r in range(3):rows[r]=list(u[3*bone+r]);rows[24+r]=[f32(x/d*DETERMINANT_SCALE) for x in cofactor([[f32(x) for x in y] for y in m])[r]]+[0.]
            w=[list(x) for x in v];w[6]=[0.]*4;t=temporaries(g)
            rows,b,loop=sent(rows);want,_=run(self.candidate,w,rows,t,bools=b,ints=[loop])
            u,b,loop=sent(u,form=form);self.assertFalse(b[0]);self.assertTrue(b[POSED_BIT]);self.assertEqual(b[TURNED_BIT],form=='mirrored')
            have,_=run(self.candidate,v,u,t,bools=b,ints=[loop])
            self.assertEqual([bits(x) for x in want['outpos']],[bits(x) for x in have['outpos']],case)
            self.assertEqual(bits(want['outcolor'][3]),bits(have['outcolor'][3]))
            worst=max([worst]+[abs(a-b)*255 for a,b in zip(want['outcolor'],have['outcolor'])]
                      +[abs(a-b) for name in ('outtex0','outtex1') for a,b in zip(want[name][:2],have[name][:2])]);draws+=1
            if d<0:
                # Without b15 the mirrored vertex is lit from behind.
                turned+=1;b[TURNED_BIT]=False;wrong,_=run(self.candidate,v,u,t,bools=b,ints=[loop])
                missed+=mapped(wrong)==mapped(have)
        # float32 rounding only: three hundredths of a step of 255 at most.
        self.assertLess(worst,.03);self.assertGreater(turned,150);self.assertLess(missed,turned*.5)
        print(f'\nfast world: {draws} draws without normal rows, at most {worst:.2g} of 255 from the inverse transpose; '
              f'{turned} mirrored vertices, {turned-missed} of them wrong without b15')

    def test_spot_rows_anywhere(self):
        """A spot light gives the same bits wherever the renderer put its rows."""
        g=random.Random(41);draws=0
        for case in range(300):
            count=g.randrange(1,7);kinds=[g.choice(('spot','spot','dist','unit')) for _ in range(count)]
            u,_=emit_rows(g,lit=True,points=kinds,fog=g.choice((None,'radial','linear')))
            v=vertex(g);v[6]=[float(3*g.randrange(4))]*4;t=temporaries(g)
            free=[[36+2*k,37+2*k] for k in range(6)]+[[12+2*k,13+2*k] for k in range(6)]+[[57,58],[59,60],[61,62],[64,65]]
            free+=[[83+3*k,84+3*k] for k in range(max(count,2)-2,4)]
            g.shuffle(free);moved=[list(r) for r in u];spots=[n for n in range(count) if kinds[n]=='spot']
            keep={n:(list(u[12+2*n]),list(u[13+2*n])) for n in spots}
            for n in spots:
                at=free.pop();moved[at[0]],moved[at[1]]=keep[n];moved[LIGHT_ROWS[n]][3]=float(at[0])
            # Normal rows 24-35 (four matrices) stay; the rest of the palette is somebody else's.
            u,b,loop=sent(u);moved,c,other=sent(moved);self.assertEqual((b,loop),(c,other))
            a,_=run(self.candidate,v,u,t,bools=b,ints=[loop]);z,_=run(self.candidate,v,moved,t,bools=c,ints=[other])
            self.assertEqual(mapped(a),mapped(z),(case,kinds));draws+=1
        print(f'\nfast world: {draws} draws with their spot rows moved, bit-identical')

    def test_screen_coordinates(self):
        """A quad at a slant whose unit 0 is a projection divided at its corners
        (FlatDraw::screenUv): rows of w alone and the corner's own coordinate
        after them give (uv w, w), and the PICA's divide for each pixel the
        projection itself all over the quad, a corner behind the eye or not.
        The fog keeps its bits. The corners' coordinates alone are off."""
        g=random.Random(58);seen=behind=wrong=0;worst=[0.,0.];counts=set();words=None
        if picasso():
            with tempfile.TemporaryDirectory(prefix='fast-world-') as tmp:
                source=Path(tmp)/'fast.v.pica';source.write_text(self.candidate)
                subprocess.run([str(picasso()),'-o',str(source.with_suffix('.shbin')),str(source)],check=True,capture_output=True)
                words=pica_vertex_interp.Shbin(str(source.with_suffix('.shbin')))
        def console(v,u,b,loop):
            rounded=pica_vertex_interp.f32;pica_vertex_interp.f32=float24
            try:return pica_vertex_interp.run(words,words.programs[0],v+[[0.]*4]*8,u+[[0.]*4],ints=[loop+(0,)]+[(0,0,0,0)]*3,bools=sum(x<<i for i,x in enumerate(b))).outputs[2]
            finally:pica_vertex_interp.f32=rounded
        for case in range(400):
            flat,_=emit_rows(g,units=g.choice(([],['uv1'])),fog=g.choice((None,'linear','radial')),curve=g.random()<.3)
            for n in range(3):flat[n]=[float(n==c) for c in range(4)]
            # A camera of the game, its picture at -w..w, and quads that lie on water: up to 150 units, near and far.
            flat[48:52]=[[f32(x) for x in r] for r in ([2.41885519,0.,0.,0.],[0.,3.28273177,0.,0.],[0.,0.,-1.85188619e-05,-5.00009251],[0.,0.,-1.,0.])]
            tilted=[list(r) for r in flat];tilted[64:67]=[[0.]*4,[0.]*4,flat[51]];tilted[67][:2]=[1.,1.];tilted[94][3]=1.
            half=g.uniform(10,150);z=20*60**g.random();a=[g.gauss(0,1) for _ in range(3)];b=[g.gauss(0,1) for _ in range(3)]
            a=[x/math.sqrt(sum(y*y for y in a)) for x in a];k=sum(x*y for x,y in zip(a,b));b=[y-k*x for x,y in zip(a,b)];b=[x/math.sqrt(sum(y*y for y in b)) for x in b]
            centre=[g.uniform(-.4,.4)*z,g.uniform(-.3,.3)*z,-z];corners=[[f32(c+half*(s*x+t*y)) for c,x,y in zip(centre,a,b)] for s,t in ((-1,-1),(1,-1),(1,1),(-1,1))]
            place=lambda p:(.5-.5*flat[48][0]*p[0]/p[2],.5+.5*flat[49][1]*p[1]/p[2])
            if min(abs(p[2]) for p in corners)<.01:continue
            outs=[]
            for p in corners:
                v=vertex(g);v[0]=p+[1.];v[2][:2]=[f32(x) for x in place(p)];v[6]=[0.]*4;t=temporaries(g)
                plain,x,_=sent(flat);without,least=run(self.candidate,v,plain,t,bools=x)
                rows,x,loop=sent(tilted);have,most=run(self.candidate,v,rows,t,bools=x,ints=[loop]);counts.add((flat[67][2]!=0,flat[70][3]>0,most-least))
                self.assertEqual({k:x for k,x in mapped(have).items() if k!='outtex0'},{k:x for k,x in mapped(without).items() if k!='outtex0'},case)
                outs.append((without['outtex0'],have['outtex0'],console(v,[[0. if x!=x else x for x in r] for r in rows],x,loop) if words else have['outtex0']))
            for ring in ((0,1,2),(0,2,3)):
                for _ in range(20):
                    share=[-math.log(1-g.random()) for _ in ring];share=[x/sum(share) for x in share]
                    p=[sum(s*corners[n][c] for s,n in zip(share,ring)) for c in range(3)]
                    if p[2]>-5 or max(abs(flat[48][0]*p[0]),abs(flat[49][1]*p[1]))>-p[2]:continue
                    seen+=1;behind+=any(corners[n][2]>0 for n in ring);want=place(p)
                    # Screen pixels of 400 by 240 between the point's place and where the PICA reads.
                    far=lambda s,t:max(400*abs(s-want[0]),240*abs(t-want[1]))
                    whole=[[sum(s*outs[n][k][c] for s,n in zip(share,ring)) for c in range(3)] for k in range(3)]
                    wrong+=far(*whole[0][:2])>1;worst=[max(w,far(x[0]/x[2],x[1]/x[2])) for w,x in zip(worst,whole[1:])]
        self.assertGreater(seen,2000);self.assertGreater(behind,50);self.assertGreater(wrong,seen//3)
        self.assertLess(worst[0],.001);self.assertLess(worst[1],.1)
        print(f'\nfast world: {seen} points of quads at a slant ({behind} beside a corner behind the eye) at most {worst[0]:.1g} pixels from their projection, {worst[1]:.2g} in 24-bit floats; '
              f'{wrong} off by more than one with the corners\' coordinates alone; {min(x for _,_,x in counts)} to {max(x for _,_,x in counts)} more instructions a vertex')

    def test_negative_controls(self):
        """A wrong bit or loop count is caught by the comparison."""
        g=random.Random(5)
        def dim(u):
            # Bone 0 is the identity, every light shines on the vertex and
            # the sum stays under the clamp at 1: every term shows.
            u=[list(r) for r in u];u[52][:3]=[.05]*3
            for i in range(3):u[i]=[float(i==j) for j in range(4)];u[24+i]=[float(i==j) for j in range(3)]+[.1]
            for k,row in enumerate(LIGHT_ROWS):u[row][:3]=[.3*k,-.2*k,5.+k];u[row+1][:3]=[.05]*3
            for row in (68,69,84,87,90,93):u[row][:3]=[1.,.04,.02]
            return [[f32(x) for x in r] for r in u]
        def differs(u,wrong=None,loop=None):
            v=vertex(random.Random(9));v[1]=[0.,0.,1.,1.];v[6]=[0.]*4;t=temporaries(g);a,_=run(self.original,v,u,t)
            rows,b,right=sent(u)
            try:c,_=run(self.candidate,v,rows,t,bools=wrong(b) if wrong else b,ints=[loop or right])
            except ZeroDivisionError:return True # A row read as something else.
            return any(not abs(x-y)<1e-5 for k,m in MAPPED.items() for x,y in zip(a[k][:len(m)],c[k][:len(m)]))
        flip=lambda bit:lambda b:[x!=(i==bit) for i,x in enumerate(b)]
        # A pair and two more with a lit alpha: every bit of theirs and the loop.
        distance,_=emit_rows(g,lit=True,points=('dist',)*4,fog='linear',alpha_lit=True);distance=dim(distance);distance[68][3]=1.05
        for row in (54,56,83,86,89,92):distance[row][3]=f32(.04)
        self.assertEqual(sent(distance)[2],(1,0,3));self.assertTrue(sent(distance)[1][12]);self.assertFalse(differs(distance))
        for bit in (1,5,6,8,12):self.assertTrue(differs(distance,flip(bit)),bit)
        for wrong in ((0,0,3),(2,0,3),(1,0,2),(1,3,3)):self.assertTrue(differs(distance,loop=wrong),wrong)
        # Two without: the same but for the loop.
        two,_=emit_rows(g,lit=True,points=('dist',)*2);two=dim(two);self.assertTrue(sent(two)[1][12]);self.assertFalse(differs(two))
        for bit in (1,12):self.assertTrue(differs(two,flip(bit)),bit)
        # b12 on for spot lights skips their own terms.
        u,_=emit_rows(g,lit=True,points=('spot',)*4,fog='linear');u=dim(u)
        self.assertFalse(sent(u)[1][12]);self.assertFalse(differs(u));self.assertTrue(differs(u,flip(12)))

    def test_output_rule_and_size(self):
        self.assertEqual(output_rule(self.original),[])
        self.assertEqual(output_rule(self.candidate),[])
        for control in self.controls.values():self.assertEqual(output_rule(control),[]);self.assertLessEqual(static_size(control),512)
        # The walk finds a missing and a repeated write.
        self.assertTrue(output_rule(self.candidate.replace('    .else\n        mov outtex2, r7\n','    .else\n',1)))
        self.assertTrue(output_rule(self.candidate.replace('    mov outpos, r8\n','    mov outpos, r8\n    mov outpos.x, r8\n',1)))
        self.assertLessEqual(static_size(self.candidate),512)
        print(f'\nfast world: {static_size(self.original)} -> {static_size(self.candidate)} instructions in the program')

    def test_executed_instructions(self):
        g=random.Random(3);rows=[]
        cases=[('unlit, no fog',dict()),('unlit, radial fog',dict(fog='radial')),
               ('lit, 2 directional, radial fog',dict(lit=True,fog='radial'))]
        for kind in ('dist','unit'):
            cases+=[(f'lit, {n} {kind} points, radial fog',dict(lit=True,points=(kind,)*n,fog='radial')) for n in (1,2)]
            cases+=[(f'lit, {n} {kind} points, lit alpha, radial fog',dict(lit=True,points=(kind,)*n,fog='radial',alpha_lit=True)) for n in (1,2,3,4,6)]
        cases+=[('lit, 2 dist points, linear fog',dict(lit=True,points=('dist',)*2,fog='linear')),
                ('lit, 1 spot point, radial fog',dict(lit=True,points=('spot',),fog='radial')),
                ('lit, 4 spot points, radial fog',dict(lit=True,points=('spot',)*4,fog='radial')),
                ('lit, 2 dist points, radial fog, UV transform',dict(lit=True,points=('dist',)*2,fog='radial',units=['uv0']))]
        for label,cfg in cases:
            # The game's draws have no directional light: beside one point a black one.
            u,_=emit_rows(g,**cfg)
            if len(cfg.get('points',()))==1:u[55]=u[56]=[0.]*4
            v=vertex(random.Random(9));v[1]=[0.,0.,1.,1.];counts=[run(self.original,v,u,None)[1]]
            for each,program in ((True,self.controls[False,True]),(False,self.candidate)):
                x,b,loop=sent(u,each=each);counts.append(run(program,v,x,None,bools=b,ints=[loop])[1])
            rows.append((label,*counts))
        print('\nexecuted instructions per vertex (slot 8 -> each light on its own -> fast):')
        for label,*counts in rows:print(f'  {label:52s} {counts[0]:4d} -> {counts[1]:4d} -> {counts[2]:4d}')
        # One more only for one light without falloff in a draw with a lit alpha.
        for label,before,each,after in rows:self.assertLess(each,before,label);self.assertLessEqual(after,each+label.startswith('lit, 1 unit points, lit alpha'),label)
        u,_=emit_rows(g,lit=True,points=('dist',)*2,fog='radial');v=vertex(random.Random(9));v[1]=[0.,0.,1.,1.];counts={}
        for form,sign in (('rows',1.),('posed',1.),('mirrored',1.),('mirrored, turned',-1.)):
            for r in range(3):u[r]=[float(r==c)*(sign if c==0 else 1.) for c in range(4)];u[24+r]=[float(r==c) for c in range(4)]
            v[6]=[0.]*4;x,b,loop=sent(u,form=form.split(',')[0])
            _,counts[form]=run(self.candidate,v,x,None,bools=b,ints=[loop])
        print('  normals of that draw by '+', '.join(f'{k}: {n}' for k,n in counts.items()))
        self.assertEqual([n-counts['rows'] for n in counts.values()],[0,6,12,14])
        dominant=next(counts for label,*counts in rows if label=='lit, 2 dist points, radial fog')
        self.assertLessEqual(dominant[2],dominant[1]-10);self.assertLessEqual(dominant[1],dominant[0]-30)

    @unittest.skipUnless(picasso(),'picasso not installed')
    def test_assembled(self):
        with tempfile.TemporaryDirectory(prefix='fast-world-') as tmp:
            out={}
            for name,text in (('short',self.original),('fast',self.candidate)):
                (Path(tmp)/f'{name}.v.pica').write_text(text)
                subprocess.run([str(picasso()),'-o',str(Path(tmp)/f'{name}.shbin'),str(Path(tmp)/f'{name}.v.pica')],check=True,capture_output=True)
                self.assertEqual(check_pica_shader.check(Path(tmp)/f'{name}.shbin'),[],name)
                out[name]=binary_abi(Path(tmp)/f'{name}.shbin',95)
            words=out['fast'].pop('instructions');before=out['short'].pop('instructions')
            self.assertEqual(out['fast'],out['short'])
            self.assertLessEqual(words,512)
            self.assertEqual(words,static_size(self.candidate))
            # The assembled words compute what the source says (mad, relative
            # sources, bools and the loop as picasso encoded them).
            shbin=pica_vertex_interp.Shbin(str(Path(tmp)/'fast.shbin'));program=shbin.programs[0]
            self.assertEqual([r for _,r,_ in program.outputs[:1]],[0])
            g=random.Random(51);forms=set();far=0.
            for case in range(400):
                form=g.choice(('rows','posed','mirrored'))
                alpha=g.random()<.4
                u,_=emit_rows(g,lit=alpha or g.random()<.9,points=[g.choice(('dist','dist','unit') if case%3 else ('dist','unit','spot')) for _ in range(g.randrange(7 if alpha else 5))],
                              fog=g.choice((None,'linear','radial')),units=g.choice(([],['uv0'],['normal'])),alpha_lit=alpha)
                quad=None
                if u[52][3]>0 and g.random()<.4:
                    curved=g.random()<.5;quad=(g.randrange(4),g.choice((36,53)),3 if curved else 2,curved)
                    for row in range(82,94):u[row]=[f32(g.uniform(*((-9,9) if row<85 else (-2,2) if row<89 else (0,.2)))) for _ in range(4)]
                    if curved:u[68:70]=[[f32(g.uniform(-2,2)) for _ in range(4)] for _ in range(2)]
                    for row in range(quad[1],quad[1]+3*quad[2],quad[2]):
                        u[row:row+quad[2]]=[[f32(g.uniform(-9,9)) for _ in range(3)]+[.1],[.1,.2,.3,.05],[f32(g.uniform(-2,2)) for _ in range(4)]][:quad[2]]
                v=vertex(g);u,b,loop=sent(u,form=form,quad=quad);u=[[0. if x!=x else x for x in r] for r in u];forms.add((form,b[QUAD_BIT],b[5],b[DISTANCE_BIT]))
                want,count=run(self.candidate,v,u,None,bools=b,ints=[loop])
                have=pica_vertex_interp.run(shbin,program,v+[[0.]*4]*8,u+[[0.]*4],ints=[loop+(0,)]+[(0,0,0,0)]*3,bools=sum(x<<i for i,x in enumerate(b)))
                for register,name in enumerate(OUTPUTS):
                    for c in MAPPED[name]:
                        x,y=want[name][AXIS.index(c)],have.outputs[register][AXIS.index(c)]
                        far=max(far,abs(x-y)/max(1.,abs(x)))
            self.assertEqual(len(forms),24);self.assertLess(far,1e-5)
            print(f'\nfast world: assembled {before} -> {words} instructions, same interface, output rule holds; '
                  f'400 draws run from the binary within {far:.1g} of the source')

    def test_build(self):
        """The diagnostic build's slot 17 is this program, made from its own slot 8, and 19 and 20 its controls."""
        if BUILD is None:self.skipTest('no diagnostic build given')
        short=(BUILD/'native_short_rigid_projective.v.pica').read_text()
        self.assertEqual(short,self.original)
        self.assertEqual((BUILD/'native_fast_rigid_projective.v.pica').read_text(),fast(short))
        self.assertEqual((BUILD/'native_fogtable_rigid_projective.v.pica').read_text(),fast(short,table=True))
        self.assertEqual((BUILD/'native_eachlight_rigid_projective.v.pica').read_text(),fast(short,each=True))
        shbin=BUILD/'native_fast_rigid_projective.shbin'
        self.assertEqual(check_pica_shader.check(shbin),[])
        before=binary_abi(BUILD/'native_short_rigid_projective.shbin',95);after=binary_abi(shbin,95)
        before.pop('instructions');words=after.pop('instructions')
        self.assertEqual(after,before)
        self.assertEqual(words,static_size(self.candidate))


if __name__=='__main__':
    import sys
    if len(sys.argv)>1 and not sys.argv[1].startswith('-'):BUILD=Path(sys.argv.pop(1)).expanduser().resolve()
    unittest.main()
