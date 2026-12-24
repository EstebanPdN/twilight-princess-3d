"""Four lights at once with their cones (native/light_rows.hpp, b14 of the fast
world program), and one or two without a cone (b12), against GX's own formula.

tests/light_rows_test.cpp proves on random draws that every light has a place
and that no place is a row the draw reads for something else. Here the rows of
the same code go through the generated vertex program in the host interpreter
(test_native_shader.py), and the lit colour is compared with a GX channel
computed in double precision from the lights and the normal matrices: diffuse
clamp, cone, distance falloff. tests/native_engine_test.cpp (everyLight) reads
the renderer's own rows back.

Run: python3 -m unittest test_light_rows   (from Tools/3ds)
"""
from pathlib import Path
import math
import random
import struct
import subprocess
import tempfile
import unittest

from fast_world import fast, POSED_BIT, QUAD_BIT
from test_fast_world import FALLOFF_ROWS, LIGHT_ROWS, cofactor, determinant, f32, flags, float24, picasso, run, slot8, temporaries
import pica_vertex_interp

ROOT=Path(__file__).resolve().parents[2]
SOURCE=ROOT/'Source/platforms/3ds'
FORMS=('rows','posed','mirrored')
AMBIENT=[f32(.08),f32(.1),f32(.12)]


def dot(a,b):return sum(x*y for x,y in zip(a,b))
def unit(a):n=math.sqrt(dot(a,a));return [x/n for x in a]


def joint(g,form):
    """(position rows, normal rows) of one matrix: any whose cofactors are its
    normals, and with normal rows of their own also one that has none."""
    while True:
        m=[[g.uniform(-1,1) for _ in range(3)] for _ in range(3)];s=[g.choice((.2,.6,1.,1.,2.)) for _ in range(3)]
        m=[[f32(x*k) for x,k in zip(r,s)] for r in m];d=determinant(m)
        if abs(d)>.05*s[0]*s[1]*s[2] and (d>0 or form!='posed'):break
    if form=='rows' and g.random()<.4:n=[[f32(g.uniform(-1,1)) for _ in range(3)] for _ in range(3)]
    else:n=[[x/d for x in r] for r in cofactor(m)]
    return [r+[f32(g.uniform(-3,3))] for r in m],n


def cone(g,curved=False):
    """GXInitLightSpot (d_kankyo.cpp dKy_nativeGlobalLights) up to 90 degrees,
    whose cosine is just under 0 in floats: the lines, COS and FLAT, or COS2,
    SHARP, RING1 and RING2 (the narrowest of the game's rooms has 20)."""
    least=20 if curved else 5;cr=f32(math.cos(f32(math.radians(g.choice((90,g.uniform(least,85),g.uniform(least,85)))))));one=1-cr;d=one*one
    if curved:return g.choice(((0.,-cr/one,1/one),(cr*(cr-2)/d,2/d,-1/d),(-4*cr/d,4*(1+cr)/d,-4/d),(1-2*cr*cr/d,4*cr/d,-2/d)))
    return g.choice(((-1000*cr,1000.,0.),(-cr/one,1/one,0.),(-cr/one,1/one,0.)))


def draw(g,form,lights,bones,cones,curved=0):
    points=[]
    for n in range(lights):
        position=[g.uniform(-9,9) for _ in range(3)]
        # Aimed near the vertices, so that they lie across the cone's edge.
        aim=unit([p-g.uniform(-4,4) for p in position])
        p=dict(position=position,color=[g.uniform(0,.35) for _ in range(3)],falloff=(1.,0.,0.) if g.random()<.2 else (1.,g.uniform(0,.2),g.uniform(0,.05)),
               direction=aim,angle=(1.,0.,0.))
        points.append({k:[f32(x) for x in v] for k,v in p.items()})
    for n,l in enumerate(g.sample(points,cones)):l['angle']=[f32(x) for x in cone(g,n<curved)]
    return dict(form=form,palette=[joint(g,form) for _ in range(bones)],matrices=(1<<bones)-1,points=points,units=g.choice((0,0,1,2,6,7)),projected=0)


def spot(l):return l['angle']!=[1.,0.,0.]


def lit(d,v):
    """The channel of one vertex: GX_AF_SPOT, GX_DF_CLAMP, material from the vertex;
    a lit alpha the same way, from its own ambient (d['alpha']) and the lights' alpha."""
    m,n=d['palette'][int(v[6][0])//3];p=[dot(r,v[0]) for r in m];q=unit([dot(r,v[1][:3]) for r in n]);total=AMBIENT+[d.get('alpha',1.)]
    for l in d['points']:
        to=[a-b for a,b in zip(l['position'],p)];far=math.sqrt(dot(to,to));to=[x/far for x in to]
        c=max(0.,dot(to,l['direction']));angular=max(0.,l['angle'][0]+l['angle'][1]*c+l['angle'][2]*c*c)
        k=max(0.,dot(q,to))*angular/(l['falloff'][0]+l['falloff'][1]*far+l['falloff'][2]*far*far)
        for i,x in enumerate(l['color']+[l.get('alpha',0.)]):total[i]+=k*x
    return [min(1.,max(0.,t))*x/255 for t,x in zip(total,v[5])]


def base(g,d):
    """What Renderer::emit writes besides the lights; what it leaves alone holds anything."""
    u=[[f32(g.uniform(-9,9)) for _ in range(4)] for _ in range(95)]
    for n,(m,x) in enumerate(d['palette']):
        if d['matrices']>>n&1:
            u[3*n:3*n+3]=[list(r) for r in m]
            if d['form']=='rows':u[24+3*n:27+3*n]=[[f32(y) for y in r]+[0.] for r in x]
    for n in range(4):u[48+n]=[f32(g.uniform(-1,1)) for _ in range(4)]
    u[52]=AMBIENT+[2. if len(d['points'])>2 else 1.]
    for n in range(3):
        if d['units']>>n&1:u[57+2*n]=[1.,.5,0.,float(n)];u[58+2*n]=[0.,1.,.5,0.]
    u[63]=[float(d['units']>>n&1) for n in range(3)]+[0.];u[67]=[0.]*4;u[70]=[0.]*4;u[81]=[-1.]*4;u[94]=[0.]*4
    return u


def together(g,d,sent):
    """(rows, bools, i0) of the draw as light_rows.hpp sends it."""
    u=base(g,d);u[82:94]=sent['rows'];each=3 if sent['any'] else 2
    if sent['any']:u[68:70]=sent['curve']
    for n in range(sent['singles']):at=sent['first']+n*sent['step'];u[at:at+each]=sent['single'][each*n:each*n+each]
    return u,*flags(u,False,d['form'],(sent['singles'],sent['first'],sent['step'],sent['any']))


def apart(g,d):
    """The same with six lights at most one by one, cones beside four matrices."""
    u=base(g,d);points=d['points']
    for n,(at,fall) in enumerate(zip(LIGHT_ROWS,FALLOFF_ROWS)):
        l=points[n] if n<len(points) else None;u[at]=(l['position']+[12.+2*n if spot(l) else .5 if l['falloff']==[1.,0.,0.] else 1.]) if l else [0.,0.,1.,0.]
        u[at+1]=(l['color'] if l else [0.]*3)+[l.get('alpha',0.) if l else 0.];u[fall]=(l['falloff'] if l else [1.,0.,0.])+[0.]
        if l and spot(l):u[12+2*n]=l['direction']+[0.];u[13+2*n]=l['angle']+[0.]
    if 'alpha' in d:u[68][3]=f32(1+d['alpha'])
    return u,*flags(u,False,d['form'])


def beside(g,d):
    """The first two lights as a pair, more one by one (Renderer::emit)."""
    u=base(g,d);k=[]
    for n in range(max(2,len(d['points']))):
        l=d['points'][n] if n<len(d['points']) else dict(position=[0.]*3,color=[0.]*3,falloff=d['points'][0]['falloff']);at=LIGHT_ROWS[n]
        u[at]=l['position']+[1.];u[at+1]=l['color']+[l.get('alpha',0.)];k.append(l['falloff'])
        if n>1:u[at+2]=l['falloff']+[0.]
    for n in range(len(d['points']),6):
        if len(d['points'])>2:u[LIGHT_ROWS[n]]=[0.]*4
    u[68]=[0.]*3+[f32(1+d['alpha']) if 'alpha' in d else 0.];u[69]=[k[0][1],k[1][1],k[0][2],k[1][2]]
    return u,*flags(u,False,d['form'])


def pairable(g,form,lights,bones,alpha):
    d=draw(g,form,lights,bones,0)
    if alpha:
        d['alpha']=g.randrange(120)/255
        for l in d['points']:l['alpha']=f32(g.uniform(0,.35))
    return d


def vertex(g,d):
    v=[[f32(g.uniform(-2,2)) for _ in range(3)]+[1.],[f32(x) for x in unit([g.gauss(0,1) for _ in range(3)])]+[1.]]
    v+=[[f32(g.uniform(-2,2)),f32(g.uniform(-2,2)),0.,1.] for _ in range(3)]
    bone=g.choice([n for n in range(16) if d['matrices']>>n&1])
    return v+[[float(g.randrange(256)) for _ in range(4)],[float(3*bone)]*4,[255.,0.,0.,0.]]


class LightRows(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.program=fast(slot8());cls.each=fast(slot8(),each=True);cls.folder=tempfile.TemporaryDirectory(prefix='light-rows-');cls.binary=Path(cls.folder.name)/'rows'
        subprocess.run(['clang++','-std=c++20','-O1','-g','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-I'+str(SOURCE/'native'),
                        str(SOURCE/'tests/light_rows_test.cpp'),'-o',str(cls.binary)],check=True)

    @classmethod
    def tearDownClass(cls):cls.folder.cleanup()

    def sent(self,draws):
        """What Renderer::emit makes of the lights of each draw."""
        data=b''
        for d in draws:
            data+=struct.pack('<6I',FORMS.index(d['form']),d['matrices'],d['units'],d['projected'],len(d['points']),0)
            for l in d['points']:data+=struct.pack('<16f',*(x for k in ('position','color','falloff','direction','angle') for x in l[k]),0.)
            data+=bytes(64*(8-len(d['points'])))
        # From a file: with both ends on pipes the two waited for each other for ever (macOS 27).
        size=20+4*4*26;asked=Path(self.folder.name)/'draws';asked.write_bytes(data)
        with asked.open('rb') as file:out=subprocess.run([str(self.binary),'sent'],stdin=file,stdout=subprocess.PIPE,check=True).stdout
        self.assertEqual(len(out),size*len(draws))
        found=[]
        for x in struct.iter_unpack('<5I104f',out):
            r=[list(x[5+4*n:9+4*n]) for n in range(26)];found.append(dict(zip(('packed','singles','first','step','any'),x))|{'rows':r[:12],'curve':r[12:14],'single':r[14:]})
        return found

    def shade(self,g,v,rows,bools,loop,program=None):return run(program or self.program,v,rows,temporaries(g),bools=bools,ints=[loop or (0,0,0)])

    def test_placement(self):
        """The properties, in C++ (tests/light_rows_test.cpp)."""
        print('\n'+subprocess.run([str(self.binary)],stdout=subprocess.PIPE,text=True,check=True).stdout.strip())

    def test_gx_formula(self):
        g=random.Random(77);draws=[]
        for n in range(3000):
            form=FORMS[n%3];lights=g.randrange(2,9)
            bones=g.choice((16,g.randrange(1,17))) if form!='rows' else g.randrange(1,9 if lights>2 else 5)
            cones=g.randrange(lights==2,(min(4,lights) if n&1 else lights)+1) # Two take it with a cone.
            draws.append(draw(g,form,lights,bones,cones,0 if n&1 else g.randrange(min(4,cones)+1)))
        # The renderer cuts a mesh whose matrices leave no room: a range of it.
        cut=0
        while none:=[d for d,s in zip(draws,self.sent(draws)) if not s['step']]:
            cut+=not cut and len(none)
            for d in none:d['matrices']&=~(1<<g.randrange(16))
        worst=0.;lights=cones=curved=five=0;kinds=set()
        for d,s in zip(draws,self.sent(draws)):
            self.assertTrue(s['packed']);mine=sum(map(spot,d['points']));bent=sum(l['angle'][2]!=0 for l in d['points']);self.assertEqual(s['any'],bent>0 or mine>4)
            for _ in range(2):
                v=vertex(g,d);a,_=self.shade(g,v,*together(g,d,s));want=lit(d,v);lights+=len(d['points']);cones+=mine;curved+=bent;five+=mine>4
                error=max(abs(x-y) for x,y in zip(a['outcolor'],want));worst=max(worst,error);kinds.add((d['form'],s['singles'],s['first']==53,s['any']))
                self.assertLess(error,1/2550,(d,s,v,a['outcolor'],want))
        self.assertGreater(cut,20);self.assertGreater(len(kinds),36);self.assertGreater(five,500)
        print(f'\nlight quad: {2*len(draws)} vertices under {lights} lights, {cones} with a cone ({curved} of them curved, {five} vertices under more than four), colour within {255*worst:.4f} of a step of 255 of GX\'s formula; {cut} draws cut')

    def test_pair(self):
        """One and two lights without a cone, and up to six with a lit alpha, against
        the same formula; then a row, a lane or a bit left out."""
        g=random.Random(78);worst=0.;kinds=set()
        for n in range(3000):
            alpha=n%4==0;form=FORMS[n%3];d=pairable(g,form,g.randrange(1,7 if alpha else 3),g.randrange(1,9 if form=='rows' else 17),alpha);v=vertex(g,d)
            u,b,loop=beside(g,d);a,_=self.shade(g,v,u,b,loop);self.assertEqual((b[5],b[6],b[12],b[QUAD_BIT]),(len(d['points'])>2,alpha,True,False))
            error=max(abs(x-y) for x,y in zip(a['outcolor'],lit(d,v)));worst=max(worst,error);kinds.add((form,len(d['points']),alpha));self.assertLess(error,1/2550,(d,v))
        self.assertEqual(len(kinds),3*(2+6))
        print(f'\nlight pair: 3000 vertices under one or two lights, up to six with a lit alpha, colour and alpha within {255*worst:.1g} of a step of 255 of GX\'s formula')
        for lights,alpha in ((2,False),(2,True),(4,True)):
            d=pairable(g,'rows',lights,1,alpha);d['units']=0;d['palette']=[([[1.,0.,0.,0.],[0.,1.,0.,0.],[0.,0.,1.,0.]],[[1.,0.,0.],[0.,1.,0.],[0.,0.,1.]])]
            for i,p in enumerate(d['points']):p.update(position=[f32(.3*i),f32(.2*i),5.],falloff=[1.,f32(.02),f32(.01)],color=[f32(.1)]*3,**dict(alpha=f32(.1)) if alpha else {})
            if alpha:d['alpha']=.1
            v=vertex(g,d);v[0]=[.1,.1,0.,1.];v[1]=[0.,0.,1.,1.];v[5]=[255.]*4;v[6]=[0.]*4;u,b,loop=beside(g,d);want=lit(d,v)
            def shows(u,b,loop):
                try:a,_=self.shade(g,v,u,b,loop)
                except (ZeroDivisionError,AssertionError):return True
                return not max(abs(x-y) for x,y in zip(a['outcolor'],want))<=1e-5
            self.assertFalse(shows(u,b,loop));self.assertGreater(want[0],.15)
            for bit in (1,12,*((5,) if lights>2 else ()),*((6,) if alpha else ())):self.assertTrue(shows(u,[x!=(n==bit) for n,x in enumerate(b)],loop),bit)
            if lights>2:
                for wrong in ((0,0,3),(1,3,3),(1,0,2)):self.assertTrue(shows(u,b,wrong),wrong)
            for row in (53,54,55,56,69,*((68,) if alpha else ()),*(range(82,82+3*(lights-2)))):
                for lane in range(4):
                    # w of a position says only that the light is there; without a lit alpha nobody reads a colour's, and of row 68 the last alone is read.
                    if row in (53,55,82,85) and lane==3 or row in (54,56) and lane==3 and not alpha or row==68 and lane<3 or row in (84,87) and lane==3:continue
                    other=[list(r) for r in u];other[row][lane]+=.5;self.assertTrue(shows(other,b,loop),(row,lane))

    def test_negative_controls(self):
        """A light, a cone or a bit left out shows: with cones that are lines, with
        a curved one and with five."""
        g=random.Random(3);d=draw(g,'posed',7,9,0);d['units']=0;d['palette']=[([[1.,0.,0.,0.],[0.,1.,0.,0.],[0.,0.,1.,0.]],[[1.,0.,0.],[0.,1.,0.],[0.,0.,1.]])]*9
        for angles in ([[-4.,5.,0.]]*3,[[-4.,5.,0.]]*2+[[0.,-4.,5.]],[[-4.,5.,0.]]*5):
            for i,p in enumerate(d['points']):p.update(position=[f32(.3*i),f32(.2*i),5.],direction=[0.,0.,1.],angle=([[1.,0.,0.]]*7+angles)[len(angles)+i],falloff=[1.,0.,0.],color=[f32(.06)]*3)
            v=vertex(g,d);v[0]=[.1,.1,0.,1.];v[1]=[0.,0.,1.,1.];v[5]=[255.]*4;s,=self.sent([d]);any=angles[-1][2]>0 or len(angles)>4
            self.assertEqual((s['packed'],s['singles'],s['any']),(1,3,any));want=lit(d,v);u,b,loop=together(g,d,s)
            def shows(u,b,loop):
                try:a,_=self.shade(g,v,u,b,loop)
                except (ZeroDivisionError,AssertionError):return True # A row read as something else, or past the last.
                return max(abs(x-y) for x,y in zip(a['outcolor'],want))>1/2550
            self.assertFalse(shows(u,b,loop));self.assertGreater(want[0],.2)
            self.assertEqual([b[n] for n in (1,5,6,12,POSED_BIT,QUAD_BIT)],[True,True,False,any,True,True])
            for bit in (5,12,QUAD_BIT):self.assertTrue(shows(u,[x!=(n==bit) for n,x in enumerate(b)],loop),bit)
            each=3 if any else 2;first,step=s['first'],s['step'];self.assertEqual(loop,(2,first,step))
            for wrong in ((1,first,step),(2,first,step+1),(2,first+1,step)):self.assertTrue(shows(u,b,wrong),wrong)
            for row in (*range(82,94),*((68,69) if any else ()),*(first+n*step+k for n in range(3) for k in range(each))):
                other=[list(r) for r in u]
                # k1 and k2 are 0 here, a0 of the plain light 1: anything else shows.
                other[row]=[x+.5 for x in other[row]];self.assertTrue(shows(other,b,loop),row)

    @unittest.skipUnless(picasso(),'picasso not installed')
    def test_console_floats(self):
        """In 24-bit floats, from the assembled words: as near to GX as the
        same lights one by one. And a vertex at a light, which takes nothing of
        it and all of the others (0 times infinity is 0 on the PICA)."""
        with tempfile.TemporaryDirectory(prefix='light-rows-') as tmp:
            words=[]
            for text in (self.program,self.each):
                source=Path(tmp)/'fast.v.pica';source.write_text(text)
                subprocess.run([str(picasso()),'-o',str(source.with_suffix('.shbin')),str(source)],check=True,capture_output=True)
                words.append(pica_vertex_interp.Shbin(str(source.with_suffix('.shbin'))))
        def console(v,u,b,loop,each=False):
            shbin=words[each]
            return pica_vertex_interp.run(shbin,shbin.programs[0],[[float24(x) for x in r] for r in v]+[[0.]*4]*8,[[float24(x) for x in r] for r in u]+[[0.]*4],
                                          ints=[(*(loop or (0,0,0)),0)]+[(0,0,0,0)]*3,bools=sum(x<<n for n,x in enumerate(b))).outputs[1]
        g=random.Random(29);lines=[draw(g,FORMS[n%3],2+n%5,1+n%4,max(n%5==0,min(2+n%5,n//15%5))) for n in range(900)]
        curves=[draw(g,FORMS[n%3],2+n%5,1+n%4,2+n%5,min(2+n%5,4,n//15%5)) for n in range(900)];curves=[d for d,s in zip(curves,self.sent(curves)) if s['any']]
        for name,draws in (('lines',lines),('any cone',curves)):
            # A FLAT cone goes from nothing to all within 1/1000 of a cosine: there one bit of it is 0.7 of a step.
            worst=[[0.,0.],[0.,0.]];total=[0.,0.];rounded=pica_vertex_interp.f32;pica_vertex_interp.f32=float24
            try:
                for d,s in zip(draws,self.sent(draws)):
                    v=vertex(g,d);want=lit(d,v);sharp=worst[any(l['angle'][1]==1000 for l in d['points'])]
                    for n,sent in enumerate((together(g,d,s),apart(g,d))):
                        error=max(abs(x-y) for x,y in zip(console(v,*sent,each=n),want));sharp[n]=max(sharp[n],error);total[n]+=error
            finally:pica_vertex_interp.f32=rounded
            print('\nlight quad in 24-bit floats, %s: at most %.3f of 255 from GX, %.2f with a FLAT cone, %.3f on average; one by one %.3f, %.2f and %.3f'%
                  (name,*(255*x for n in (0,1) for x in (worst[0][n],worst[1][n],total[n]/len(draws)))))
            self.assertLess(worst[0][0],.5/255);self.assertLess(max(worst[1]),1/255);self.assertLess(total[0],1.5*total[1])
        worst=[0.,0.];total=[0.,0.];pica_vertex_interp.f32=float24
        try:
            for n in range(900):
                d=pairable(g,FORMS[n%3],1+n%(6 if n%4==0 else 2),1+n%4,n%4==0);v=vertex(g,d);want=lit(d,v)
                for k,sent in enumerate((beside(g,d),apart(g,d))):error=max(abs(x-y) for x,y in zip(console(v,*sent,each=k),want));worst[k]=max(worst[k],error);total[k]+=error
        finally:pica_vertex_interp.f32=rounded
        print('\nlight pair in 24-bit floats: at most %.3f of 255 from GX, %.3f on average; one by one %.3f and %.3f'%tuple(255*x for k in (0,1) for x in (worst[k],total[k]/900)))
        self.assertLess(worst[0],.5/255);self.assertLess(total[0],1.2*total[1])
        # The light in a lane, then on its own. Whole numbers: the subtraction gives exactly 0.
        for at,alpha in ((n,a) for n in range(4) for a in ((False,True) if n<2 else (True,))):
            d=pairable(g,'posed',4 if alpha else 2,1,alpha);d['palette']=[([[1.,0.,0.,0.],[0.,1.,0.,0.],[0.,0.,1.,0.]],[[1.,0.,0.],[0.,1.,0.],[0.,0.,1.]])];d['units']=0;v=vertex(g,d);v[0]=[1.,2.,3.,1.]
            d['points'][at]['position']=[1.,2.,3.];want=lit(d|{'points':[l for n,l in enumerate(d['points']) if n!=at]},v)
            self.assertLess(max(abs(x-y) for x,y in zip(console(v,*beside(g,d)),want)),1/2550,(at,alpha))
        for curved in (0,1):
            d=draw(g,'posed',5,1,curved,curved);d['palette']=[([[1.,0.,0.,0.],[0.,1.,0.,0.],[0.,0.,1.,0.]],[[1.,0.,0.],[0.,1.,0.],[0.,0.,1.]])];d['units']=0;v=vertex(g,d);v[0]=[1.,2.,3.,1.]
            for at in range(5):
                other=[dict(l) for l in d['points']];other[at]=other[at]|{'position':[1.,2.,3.]};near=d|{'points':other};s,=self.sent([near]);self.assertEqual(s['any'],curved)
                want=lit(d|{'points':[l for n,l in enumerate(other) if n!=at]},v);self.assertLess(max(abs(x-y) for x,y in zip(console(v,*together(g,near,s)),want)),1/2550,at)

    def test_executed_instructions(self):
        """No draw costs more than one by one, whatever makes its normal, nor
        where its cones went into the colour there: eight matrices with their
        normal rows. From three lights on four at once cost less; one or two
        without a cone go as a pair."""
        g=random.Random(3);print('\nexecuted instructions per vertex, no fog (one by one -> together):')
        def pair(g,d,form):
            x=self.shade(g,v,*beside(g,d))[1];self.assertIn(x-55,dict(rows=(0,),posed=(6,),mirrored=(12,14))[form]);return x
        for form,lights in ((form,lights) for form in FORMS for lights in range(1,9)):
            row=[]
            for bones in (3,8) if form=='rows' else (3,):
                for cones in range(min(lights,4)+1):
                    d=draw(g,form,lights,bones,cones);d['units']=0
                    for p in d['points']:p['falloff']=[1.,f32(.1),f32(.01)]
                    s,=self.sent([d]);v=vertex(g,d)
                    alone=d if bones==3 else d|{'points':[l|{'angle':[1.,0.,0.]} for l in d['points']]}
                    before=self.shade(g,v,*apart(g,alone),self.each)[1] if lights<7 else None
                    self.assertEqual(s['packed'],lights>2 or lights==2 and cones>0 and bones==3)
                    # What makes the normal costs the same both ways: nothing, 6, or 12 to 14 where some matrix is mirrored.
                    if s['packed']:
                        after=self.shade(g,v,*together(g,d,s))[1];self.assertIn(after-70-(12*(lights-4)+1 if lights>4 else 0),dict(rows=(0,),posed=(6,),mirrored=(12,14))[form])
                    elif alone is d and cones:after=self.shade(g,v,*apart(g,d))[1] # One light and its cone.
                    else:after=pair(g,alone,form)
                    if before:self.assertLess(after,before)
                    if bones==3:row.append(f'{cones}: {before or "-"} -> {after}')
                    elif cones==1:row.append(f'in the colour: {before or "-"} -> {after}')
            print(f'  {form}, {lights} lights, cones '+', '.join(row))
        # Curved cones or more than four: four more for the four lights, three more for each beyond.
        for form,lights in ((form,lights) for form in FORMS for lights in range(2,9)):
            row=[]
            for cones,curved in ((1,1),(min(4,lights),min(4,lights)),(5,0),(lights,1)):
                if cones>lights or not curved and cones<5:continue
                d=draw(g,form,lights,3,cones,curved);d['units']=0
                for p in d['points']:p['falloff']=[1.,f32(.1),f32(.01)]
                s,=self.sent([d]);v=vertex(g,d);self.assertTrue(s['packed'] and s['any']);after=self.shade(g,v,*together(g,d,s))[1]
                before=[self.shade(g,v,*apart(g,x),self.each)[1] for x in (d,d|{'points':[l|{'angle':[1.,0.,0.]} for l in d['points']]})] if lights<7 else None
                self.assertIn(after-74-(15*(lights-4)+1 if lights>4 else 0),dict(rows=(0,),posed=(6,),mirrored=(12,14))[form])
                if before:self.assertLess(after,before[lights>2]) # Two take it where their cones have rows one by one.
                row.append(f'{cones} ({curved} curved): {before[0] if before else "-"} -> {after}')
            print(f'  {form}, {lights} lights, cones '+', '.join(row))
        # A light without falloff skips its distance (w .5): never enough.
        for form,lights,flat in ((f,n,k) for f in FORMS for n in range(1,7) for k in range(1,n+1)):
            d=draw(g,form,lights,3,0);d['units']=0
            for n,p in enumerate(d['points']):p['falloff']=[1.,0.,0.] if n<flat else [1.,f32(.1),f32(.01)]
            s,=self.sent([d]);v=vertex(g,d)
            self.assertLess(self.shade(g,v,*together(g,d,s))[1] if s['packed'] else pair(g,d,form),self.shade(g,v,*apart(g,d),self.each)[1],(form,lights,flat))


if __name__=='__main__':
    unittest.main()
