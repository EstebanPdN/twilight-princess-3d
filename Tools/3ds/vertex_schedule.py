"""Put the instructions of a vertex program in the order the PICA runs fastest.

A vertex unit starts one instruction a cycle, but one that reads a register
still being computed waits until everything in flight is done (New 3DS, the
probes of 2026-12-27: WAIT below). The programs, written like the formulas,
spend more cycles waiting than working. This changes the order inside each
straight run of instructions and the temporaries that hold its inner values,
nothing else: the same operations on the same values, so the same bits.

cycles() tells what a run of instructions costs. test_vertex_schedule.py runs
the programs before and after on the same draws.
"""
import re

# Cycles until a result can be read.
WAIT={'mad':4,'rcp':4,'rsq':4,'dp3':5,'dp4':5,'mova':4,'cmp':4}
USUAL=3
TOKEN=re.compile(r'-?(u\[[^\]]+\]|[a-z][a-z0-9]*)(?:\.([xyzw]+))?$')
AXIS='xyzw'
FLOW=('ifc ','ifu ','for ','.else','.end','end')


def latency(op):return WAIT.get(op,USUAL)


class Instruction:
    """One line: what it reads and writes, a register's lanes at a time."""
    def __init__(self,line):
        self.op,args=line.split(' ',1);self.args=[x.strip() for x in args.split(',')]
        op=self.op;self.writes=set();self.reads=set();self.target=None
        lanes=AXIS
        if op=='cmp':self.writes={('cmp',0)};sources=[self.args[0],self.args[3]];lanes='xy'
        else:
            name,mask=TOKEN.match(self.args[0]).groups();mask=mask or AXIS;sources=self.args[1:]
            self.target=name;self.writes={(name,c) for c in mask}
            lanes=mask if op in('mov','mova','add','mul','mad','max','min','slt','sge','flr') else 'xyz' if op=='dp3' else AXIS if op=='dp4' else 'x'
            if op not in('mov','mova','add','mul','mad','max','min','slt','sge','flr','dp3','dp4','rcp','rsq','ex2','lg2'):raise ValueError(f'Unknown instruction: {line}')
        for s in sources:
            name,swizzle=TOKEN.match(s).groups()
            if name.startswith('u['):
                if 'a0' in name:self.reads.add(('a0','x'))
                continue
            if name[0]=='r':
                swizzle=(swizzle or AXIS);swizzle=swizzle*4 if len(swizzle)==1 else swizzle
                self.reads|={(name,swizzle[AXIS.index(c)]) for c in lanes}
        self.wait=latency(op)
        # An output register: written last and in the program's order.
        self.sends=bool(self.target) and self.target.startswith('out')
        self.needs={name for name,_ in self.reads}
        self.gives={name for name,_ in self.writes if name[0]=='r' or name in('a0','cmp')}
    def renamed(self,reads,writes):
        """The line with other temporaries: reads and writes map (register, lane)."""
        if self.op=='cmp':args=[self.source(self.args[0],reads),*self.args[1:3],self.source(self.args[3],reads)]
        else:
            name,mask=TOKEN.match(self.args[0]).groups();to={writes.get((name,c),name) for c in mask or AXIS}
            if len(to)!=1:raise ValueError('A write into two registers')
            args=[to.pop()+('.'+mask if mask else '')]+[self.source(s,reads) for s in self.args[1:]]
        return f'{self.op} '+', '.join(args)
    def source(self,token,reads):
        name,swizzle=TOKEN.match(token).groups()
        if name[0]!='r':return token
        lanes=swizzle or AXIS;to={reads[name,c] for c in lanes if (name,c) in reads and (name,c) in self.reads}
        if len(to)>1:raise ValueError('A source out of two registers')
        return ('-' if token[0]=='-' else '')+(to.pop() if to else name)+('.'+swizzle if swizzle else '')


class Pipe:
    """The unit: what is in flight. Results leave in order, one a cycle."""
    __slots__=('time','flight','last')
    def __init__(self,time=0,flight=(),last=0):self.time,self.flight,self.last=time,flight,last
    def start(self,i):
        at=self.time
        for name,done in self.flight:
            if done>at and name in i.needs:at=max(at,self.last);break
        return max(at,self.last+1-i.wait)
    def after(self,i):
        at=self.start(i);done=at+i.wait
        return Pipe(at+1,tuple(x for x in self.flight if x[1]>at+1 and x[0] not in i.gives)+tuple((n,done) for n in i.gives),done)


def cycles(lines):
    """Of a straight run, until its last result."""
    pipe=Pipe()
    for x in lines:pipe=pipe.after(x if isinstance(x,Instruction) else Instruction(x))
    return max(pipe.time,pipe.last)


def webs(run,out):
    """The values of a run apart from their registers. Returns the value
    that each instruction reads and writes in a lane, and which come from
    before the run and which are read after it: those stay in their register."""
    parent={}
    def find(x):
        while parent[x]!=x:x=parent[x]
        return x
    def join(a,b):
        a,b=find(a),find(b)
        if a!=b:parent[max(a,b,key=str)]=min(a,b,key=str)
    now={};inward=set();readers=[];writers=[]
    def value(at,lane):
        if lane not in now:
            now[lane]=('in',)+lane;parent.setdefault(now[lane],now[lane]);inward.add(now[lane])
        return now[lane]
    for n,i in enumerate(run):
        r={x:value(n,x) for x in i.reads if x[0][0]=='r'}
        for name in {x[0] for x in r}: # One operand reads one register.
            mine=[v for x,v in r.items() if x[0]==name]
            for v in mine[1:]:join(mine[0],v)
        w={}
        for x in i.writes:
            if x[0][0]=='r':
                v=(n,i.target);parent.setdefault(v,v);w[x]=v;now[x]=v
        readers.append(r);writers.append(w)
    outward={find(v) for lane,v in now.items() if lane in out}
    return ([{x:find(v) for x,v in r.items()} for r in readers],[{x:find(v) for x,v in w.items()} for w in writers],{find(v) for v in inward},outward)


def order(run,out,width=60):
    """(cycles, lines) of the best order found. `out`: the lanes read after it."""
    n=len(run)
    if n<2:return None
    reads,writes,inward,outward=webs(run,out);kept=inward|outward
    def edges(apart):
        before=[set() for _ in range(n)]
        for b in range(n):
            for a in range(b):
                x,y=run[a],run[b]
                hit=y.sends and not x.sends or x.sends and y.sends
                for lane in () if hit else x.writes&(y.reads|y.writes)|x.reads&y.writes:
                    if not apart or lane[0][0]!='r':hit=True;break
                    va={v[lane] for v in (reads[a],writes[a]) if lane in v};vb={v[lane] for v in (reads[b],writes[b]) if lane in v}
                    if va&vb or va&kept and vb&kept:hit=True;break
                if hit:before[b].add(a)
        return before
    best=None
    for apart in (True,False):
        for limit in ((16,) if not apart else (16,12,9,7,5,4)):
            before=edges(apart);after=[set() for _ in range(n)]
            for b in range(n):
                for a in before[b]:after[a].add(b)
            tail=[0]*n
            for i in reversed(range(n)):tail[i]=run[i].wait+max((tail[b]-0 if run[b].needs&run[i].gives else tail[b]-run[i].wait+1 for b in after[i]),default=0)
            beam=[(0,0,Pipe(),0,())]
            for _ in range(n):
                grown={}
                for _,_,pipe,done,path in beam:
                    last=run[path[-1]].op if path else None
                    for i in range(n):
                        if done>>i&1 or any(not done>>b&1 for b in before[i]) or (last=='mova'==run[i].op):continue
                        p=pipe.after(run[i]);d=done|1<<i
                        rest=[j for j in range(n) if not d>>j&1]
                        bound=max([p.last,p.time+len(rest)]+[p.time+tail[j] for j in rest])
                        waits=p.time-len(path)-1
                        if apart and limit<16:
                            live=set()
                            for j in range(n):
                                if d>>j&1:
                                    for v in writes[j].values():
                                        if any(v in reads[k].values() for k in rest):live.add(v)
                            over=max(0,len(live)-limit)
                        else:over=0
                        key=(d,p.last-p.time,tuple(sorted((x,t-p.time) for x,t in p.flight)))
                        entry=(bound+4*over,waits+sum(tail[j] for j in rest)*.01,p,d,path+(i,))
                        if key not in grown or entry[:2]<grown[key][:2]:grown[key]=entry
                beam=sorted(grown.values(),key=lambda e:e[:2])[:width]
            for _,_,pipe,_,path in beam:
                lines=place(run,path,reads,writes,inward,outward,out) if apart else [text(run[i]) for i in path]
                if lines is None:continue
                cost=cycles(lines)
                if best is None or cost<best[0]:best=(cost,lines)
                break
    return best


def text(i):return f'{i.op} '+', '.join(i.args)


def place(run,path,reads,writes,inward,outward,out):
    """The lines in the order `path` with a register for each value, or None."""
    first,last={},{};kept=inward|outward
    for at,i in enumerate(path):
        for v in reads[i].values():first.setdefault(v,-1 if v[0]=='in' else at);last[v]=at
        for v in writes[i].values():first.setdefault(v,at);last.setdefault(v,at);last[v]=max(last[v],at)
    lanes={}
    for m in (*reads,*writes):
        for (name,c),v in m.items():lanes.setdefault(v,set()).add((name,c))
    home={}
    for v,s in lanes.items():
        names={name for name,_ in s}
        if len(names)!=1:return None
        home[v]=names.pop()
    written={x for i in run for x in i.writes}
    busy=[(name,c,-1.,1e9) for name,c in out if (name,c) not in written] # (register, lane, from, to): these pass by.
    def clash(r,v,a,b):return any(r==q and c in {x for _,x in lanes[v]} and a<t and f<b for q,c,f,t in busy)
    end=len(path)
    def span(v):
        # A write starts after the reads of its own instruction.
        return -1. if v in inward else first[v]+.5,end+1. if v in outward else last[v]+.25
    free=[f'r{n}' for n in range(16)];chosen={}
    for v in sorted(lanes,key=lambda v:(v not in kept,first[v],str(v))):
        a,b=span(v)
        if v in kept:
            passes=v in inward and v in outward and not any(v in w.values() for w in writes)
            if not passes and clash(home[v],v,a,b):return None
            chosen[v]=home[v]
        else:
            for r in [home[v]]+[r for r in free if r!=home[v]]:
                if not clash(r,v,a,b):chosen[v]=r;break
            else:return None
        for _,c in lanes[v]:busy.append((chosen[v],c,a,b))
    return [run[i].renamed({x:chosen[v] for x,v in reads[i].items()},{x:chosen[v] for x,v in writes[i].items()}) for i in path]


class Block:
    """`ifc`, `ifu` or `for` with what it holds."""
    def __init__(self,head):self.head,self.body,self.other=head,[],None


def parse(lines):
    """Lines as a list of Instruction and Block."""
    root=[];stack=[(None,root)]
    for x in lines:
        if x.startswith(('ifc ','ifu ','for ')):
            b=Block(x);stack[-1][1].append(b);stack.append((b,b.body))
        elif x=='.else':
            b,_=stack.pop();b.other=[];stack.append((b,b.other))
        elif x=='.end':stack.pop()
        else:stack[-1][1].append(Instruction(x))
    if len(stack)!=1:raise ValueError('Unbalanced program')
    return root


def live(items,after):
    """The lanes read before they are written from `items` on."""
    now=set(after)
    for x in reversed(items):
        if isinstance(x,Block):
            if x.head.startswith('for '):
                while True: # Round again: what the body reads of the turn before.
                    more=live(x.body,now)|now
                    if more==now:break
                    now=more
            else:now=live(x.body,now)|(live(x.other,now) if x.other is not None else now)
        else:now=(now-x.writes)|x.reads
    return now


def improve(items,after,report):
    """`items` with each straight run in its best order, as lines."""
    out=[];n=len(items)
    while n:
        end=n
        while n and isinstance(items[n-1],Instruction):n-=1
        if n<end:
            run=items[n:end];found=order(run,after);before=cycles(run);lines=[text(i) for i in run]
            if found and found[0]<before:lines=found[1]
            report.append((len(run),before,cycles(lines)))
            out=lines+out;after=live(run,after);continue
        n-=1;x=items[n];inside=live([x],after)|after if x.head.startswith('for ') else after
        part=[x.head]+improve(x.body,inside,report)
        if x.other is not None:part+=['.else']+improve(x.other,after,report)
        out=part+['.end']+out;after=live([x],after)
    return out


def split(source):
    """What is before the body, its lines, and what is after."""
    head,body=source.split('.proc main\n',1);lines=[x.split(';',1)[0].strip() for x in body.splitlines()];lines=[x for x in lines if x]
    if lines[-2:]!=['end','.end'] or 'end' in lines[:-2]:raise ValueError('Unknown end of the program')
    return head,lines[:-2]


def schedule(source,report=None):
    """The program `source` (picasso) with its body in the best order found."""
    head,lines=split(source);done=improve(parse(lines),set(),report if report is not None else [])
    depth=1;out=[]
    for x in done:
        if x in('.end','.else'):depth-=1
        out.append('    '*depth+x)
        if x=='.else' or x.startswith(('ifc ','ifu ','for ')):depth+=1
    return head+'.proc main\n'+'\n'.join(out)+'\n    end\n.end\n'
