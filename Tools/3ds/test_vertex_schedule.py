"""The programs that vertex_schedule.py and world_cases.py order, against their
sources: the same bits in every output, on the same draws.

Run: python3 -m unittest test_vertex_schedule   (from Tools/3ds)
"""
import os,subprocess,tempfile
from pathlib import Path
from check_pica_shader import load
from share_descriptors import field,share
import random
import re
import unittest

from fast_world import fast
from test_fast_world import NATIVE,configurations,emit_rows,mapped,output_rule,run,sent,slot8,static_size,temporaries,vertex
from vertex_schedule import Instruction,cycles,parse,schedule,split
from world_cases import CASES,FORMS,known,needed,straight


def bodies(items):
    """Every straight run of a parsed program."""
    now=[]
    for x in items:
        if isinstance(x,Instruction):now.append(x)
        else:
            yield now;now=[];yield from bodies(x.body);yield from bodies(x.other or [])
    yield now


class VertexSchedule(unittest.TestCase):
    @classmethod
    def setUpClass(cls):cls.source=fast(slot8())

    def draws(self):
        g=random.Random(5)
        for label,u,motion in configurations():
            rows,b,loop=sent(u,motion);yield label,rows,b,loop,vertex(g,motion),temporaries(g)

    def test_whole_program(self):
        report=[];new=schedule(self.source,report);n=0
        self.assertLessEqual(static_size(new),512);self.assertEqual(output_rule(new),[])
        self.assertTrue(all(after<=before for _,before,after in report))
        for run_ in bodies(parse(split(new)[1])):
            self.assertFalse(any(a.op==b.op=='mova' for a,b in zip(run_,run_[1:])))
        for label,u,b,loop,v,t in self.draws():
            ran=dict(bools=b,ints=[loop]);n+=1
            self.assertEqual(mapped(run(self.source,v,u,t,**ran)[0]),mapped(run(new,v,u,t,**ran)[0]),label)
        print(f'\nvertex schedule: {n} draws bit-identical; straight runs {sum(b for _,b,_ in report)} cycles before, {sum(a for *_,a in report)} after')

    def test_straight_programs(self):
        """Any case without a loop or a compare of its own."""
        head=split(self.source)[0];items=parse(split(self.source)[1]);made={};n=0
        for label,u,b,loop,v,t in self.draws():
            word=sum(x<<i for i,x in enumerate(b));
            if word not in made:
                old=known(items,word)
                if old is None or len(made)>=16:continue
                cost,lines=straight(self.source,word,20);self.assertLessEqual(cost,cycles(needed(old)))
                made[word]=head+'.proc main\n'+'\n'.join(lines)+'\n    end\n.end\n';self.assertEqual(output_rule(made[word]),[])
            ran=dict(bools=b,ints=[loop]);n+=1
            self.assertEqual(mapped(run(self.source,v,u,t,**ran)[0]),mapped(run(made[word],v,u,t,**ran)[0]),label)
        self.assertGreater(len(made),8)
        print(f'\nvertex schedule: {len(made)} straight programs, {n} draws bit-identical')

    def test_native_programs(self):
        """native/straight_N.v.pica, as the renderer picks them (fast_world.hpp straightCases)."""
        header=(NATIVE/'fast_world.hpp').read_text();table=header.split('inline constexpr Straight straightCases[]{',1)[1].split('};',1)[0]
        cases=[(int(b,16),form) for b,form in re.findall(r'\{0x(\w+),Form::(\w+)\}',table)];self.assertEqual(cases,CASES)
        self.assertEqual(len(list(NATIVE.glob('straight_*.v.pica'))),len(cases))
        g=random.Random(9);items=parse(split(self.source)[1]);size=0
        for n,(word,form) in enumerate(cases):
            source=(NATIVE/f'straight_{n}.v.pica').read_text();self.assertIn(f'.entry straight{n}\n.proc straight{n}\n',source)
            plain=source.replace(f'.entry straight{n}\n.proc straight{n}\n','.proc main\n');size+=static_size(plain)
            self.assertEqual(*[[x for x in split(y)[0].splitlines() if x and x[0]!=';'] for y in (plain,self.source)]) # Registers, constants and outputs.
            run_=[Instruction(x) for x in split(plain)[1]];self.assertEqual([i.op for i in run_[-5:]],['mov']*5)
            self.assertTrue(all(i.sends for i in run_[-5:]) and not any(i.sends for i in run_[:-5]))
            self.assertEqual(sorted(i.op for i in run_),sorted(i.op for i in needed(known(items,word,FORMS[form]))));self.assertEqual(output_rule(plain),[])
            b=[bool(word>>i&1) for i in range(16)];quad=b[14]
            for _ in range(150):
                u,_=emit_rows(g,lit=True,points=('dist',)*(4 if quad else 2),fog='radial',material=b[2])
                if quad:
                    for r in range(82,94):u[r]=[g.uniform(-1,1) for _ in range(4)]
                    for r in (89,90):u[r]=[g.uniform(0,.1) for _ in range(4)]
                    u[82:85]=[[g.uniform(-5,5) for _ in range(4)] for _ in range(3)]
                else:u[69]=[g.uniform(0,.1) for _ in range(4)]
                u[70]=[g.uniform(-1,1),g.uniform(-1,1),0.,.0286]
                for at,x in FORMS[form].items():
                    if at!='v7.w':u[at[0]][at[1]]=float(x)
                v,t=vertex(g),temporaries(g);ran=dict(bools=b,ints=[(0,0,0)])
                self.assertEqual(mapped(run(self.source,v,u,t,**ran)[0]),mapped(run(plain,v,u,t,**ran)[0]),(n,hex(word)))
        self.assertLessEqual(size,512);print(f'\nstraight world programs: {len(cases)}, {size} instructions, 150 draws each bit-identical')

    def test_shared_code(self):
        """The descriptors that both binaries share, and the parts sent as draws change program."""
        picasso=Path(os.environ.get('DEVKITPRO','/opt/devkitpro'))/'tools/bin/picasso'
        if not picasso.exists():self.skipTest('no picasso')
        with tempfile.TemporaryDirectory() as folder:
            at=Path(folder);(at/'general.v.pica').write_text(self.source)
            for name,files in (('general',[at/'general.v.pica']),('own',[NATIVE/f'straight_{n}.v.pica' for n in range(len(CASES))])):
                subprocess.run([picasso,'-o',at/(name+'.shbin'),*files],check=True)
            general,own=((at/(name+'.shbin')).read_bytes() for name in ('general','own'))
            (at/'cases.shbin').write_bytes(share(own,general))
            (code,table,main),(before,was,_),(after,now,cases)=(load(at/(name+'.shbin')) for name in ('general','own','cases'))
            self.assertEqual(list(now[:len(table)]),list(table))
            for old,new in zip(before,after,strict=True): # The same instruction with the same descriptor.
                mask=field(old);self.assertEqual(old&~mask,new&~mask)
                if mask:self.assertEqual(was[old&mask],now[new&mask])
            starts=[entry for entry,_,_ in cases];self.assertEqual(starts,sorted(starts))
            text='\n'.join(' '.join('%x'%x for x in (len(words),*words)) for words in (code,table,[main[0][0]],after,now,starts))
            (at/'words').write_text(text)
            subprocess.run(['clang++','-std=c++20','-O1','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',NATIVE.parent/'tests/shared_code_test.cpp','-o',at/'test'],check=True)
            print('\n'+subprocess.run([at/'test',at/'words'],check=True,capture_output=True,text=True).stdout)


if __name__=='__main__':unittest.main()
