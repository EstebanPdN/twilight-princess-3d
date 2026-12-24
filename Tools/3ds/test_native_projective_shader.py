#!/usr/bin/env python3
"""Native position->STQ source algebra and binary ABI. Never GPU execution."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import math
from test_native_shader import execute,fixtures,binary_abi

ROOT=Path(__file__).resolve().parents[2]
NATIVE=ROOT/'Source/platforms/3ds/native'

def inputs():
    for case,(v,u,_,_) in enumerate(fixtures()):
        uv=[[1.,0.,0.,0.],[0.,1.,0.,0.],[.5,.25,-.125,2.],[0.,1.,.25,0.],[1.,0.,.125,0.],[-.25,.5,0.,0.],[0.,float(case%2),float((case//2)%2),0.]]
        rows=[[.5,.25,-.125,1.],[-.25,1.,.5,-2.],[.125,-.25,.5,.25]]
        posed=bool(case%2)
        if case==0:rows[2]=[0.,0.,0.,1.]
        if case==1:rows[2]=[0.,0.,0.,-1.]
        if case==2:rows[2]=[1.,0.,0.,0.];v[0][0]=0.;posed=False
        yield v,u+uv+rows+[[float(posed),1.,0.,0.],[1.,0.,0.,0.],[1.,0.,0.,0.]],rows,posed

def algebra(source,rigid=False):
    total=0;signs={'positive':0,'negative':0,'zero':0}
    base=(NATIVE/('scene_rigid_uv.v.pica' if rigid else 'scene_uv.v.pica')).read_text()
    for v,u,rows,posed in inputs():
        if rigid:v[7]=[255.,0.,0.,0.]
        u.extend([[0.]*4 for _ in range(11)]+[[-1.]*4]+[[0.]*4 for _ in range(13)])
        previous=execute(base,v,u[:64]);actual=execute(source,v,u)
        for name in ['outpos','outcolor','outtex1','outtex2']:assert struct.pack('<4f',*actual[name])==struct.pack('<4f',*previous[name]),name
        # Independent affine point and weighted-position equations; never divide
        # on CPU or infer what a PICA sampler does at signed/zero Q.
        point=v[0][:3]+[1.]
        if posed:
            point=[sum(weight/255*sum(u[int(bone)+r][c]*v[0][c] for c in range(4)) for bone,weight in zip(v[6],v[7])) for r in range(3)]+[1.]
        wanted=[sum(a*b for a,b in zip(row,point)) for row in rows]
        for a,b in zip(actual['outtex0'][:3],wanted):assert abs(a-b)<=2e-4*max(1,abs(b)),(total,a,b)
        q=actual['outtex0'][2];signs['positive' if q>0 else 'negative' if q<0 else 'zero']+=1;total+=1
    assert all(signs.values()),signs
    return total,signs

def scene_algebra(source,rigid):
    count=0
    for v,u,_,_ in inputs():
        if rigid:v[7]=[255.,0.,0.,0.]
        active=2+count%5
        u[52][3]=2. if active>2 else 1.
        u[67]=[0.,0.,.875/16,.0625]
        radii=[(260+10*max(0,k-1))/64 for k in range(10)]
        u.append([-1.,-32/608,9.,float(count%2)])
        u.extend([[k,radii[min(9,i+1)]-k,0.,0.] for i,k in enumerate(radii)])
        for j in range(2):
            u[53+2*j]=[2.-j,1.,4.*j-2.,1.]
            u[68+j]=[1.,.04,.02,0.]
        u.append([-1.]*4)
        for j in range(2,6):
            u.extend([[2.-j,1.,4.*j-2.,float(j<active)],[.05,.1,.075,0.],[1.,.04,.02,0.]])
        u.append([0.]*4)
        actual=execute(source,v,u)
        def transform(first,w):
            return [sum(weight/255*sum(u[int(bone)+first+r][c]*v[w][c] for c in range(3+(w==0)))
                        for bone,weight in zip(v[6],v[7])) for r in range(3)]
        pos,normal=transform(0,0),transform(24,1)
        rgb=u[52][:3]
        length=math.hypot(*normal)
        for j in range(active):
            row=53+2*j if j<2 else 82+3*(j-2)
            delta=[a-b for a,b in zip(u[row],pos)]
            distance=math.hypot(*delta)
            if length<=1.e-6 or not distance:continue
            diffuse=max(0.,sum(a*b for a,b in zip(normal,delta))/(length*distance))
            factor=diffuse/(1+.04*distance+.02*distance**2)
            rgb=[c+factor*d for c,d in zip(rgb,u[row+1])]
        for k in range(3):
            assert abs(actual['outcolor'][k]-v[5][k]/255*min(1.,rgb[k]))<.0001
        factor=1.
        clip=actual['outpos']
        if count%2 and clip[3]>0:
            dx=-clip[1]/clip[3]-32/608
            t=max(0.,9-abs(dx)*9)
            lo=int(t)
            radius=radii[lo]+(t-lo)*(radii[min(9,lo+1)]-radii[lo])
            factor=math.hypot(dx,radius)/radius
        assert math.isclose(actual['outtex2'][0],.0625-pos[2]*.875/16*factor,rel_tol=.0002,abs_tol=.00002)
        assert actual['outtex0'][:2]==v[2][:2]
        u[67][2:]=[0.,0.]
        original_uv=execute(source,v,u)['outtex2']
        for reverse in [0,1]:
            for square in [0,1]:
                alpha=bool(count%3)
                u[81][3]=2. if alpha else -1.
                u[94]=[8.,reverse,square,0.]
                u[71][2:]=[1.,0.] if alpha else [.875,.0625]
                u[67][2:]=[1/16,.5]
                z=min(1.,max(0.,.5-pos[2]*factor/16))
                z=(1-z if reverse else z)**(1+square)
                result=2**(-8*z)
                if not reverse:result=1-result
                observed=execute(source,v,u)
                if alpha:
                    value=observed['outcolor'][3]
                    assert observed['outtex2']==original_uv
                else:
                    value=observed['outtex2'][0]
                    result=.0625+.875*result
                assert abs(value-result)<.0008,(value,result,count)
        count+=1
    return count

def spot_algebra(source,rigid):
    """Point lights marked w = 2 take GX's spot term max(0, a0 + a1 c + a2 c^2),
    c = max(0, dot(normalize(light - vertex), direction)), from rows 12+2n/13+2n
    (draws of four palette matrices or fewer); w = 1 lights ignore those rows."""
    count=0
    for v,u,_,_ in inputs():
        v[6]=[float(3*(int(b)//3%4)) for b in v[6]]
        if rigid:v[7]=[255.,0.,0.,0.]
        u[52][3]=2.
        u[67]=[0.,0.,0.,0.]
        u.append([0.]*4)
        u.extend([[0.,0.,0.,0.]]*10)
        directions=[[0.,0.,1.],[.6,0.,.8],[0.,-1.,0.],[-.48,.6,.64],[1.,0.,0.],[0.,.8,-.6]]
        coefficients=[[0.,-1.5,2.5],[-2.,3.,0.],[.25,.5,.25],[1.,0.,0.],[0.,0.,1.],[-.5,2.,-.5]]
        spots=[(count+j)%3!=0 for j in range(6)]
        for j in range(2):
            u[53+2*j]=[2.-j,1.,4.*j-2.,2. if spots[j] else 1.]
            u[54+2*j]=[.3,.2,.1,0.]
            u[68+j]=[1.,.04,.02,0.]
        u.append([-1.]*4)
        for j in range(2,6):
            u.extend([[2.-j,1.,4.*j-2.,2. if spots[j] else 1.],[.05,.1,.075,0.],[1.,.04,.02,0.]])
        u.append([0.]*4)
        for j in range(6):
            u[12+2*j]=directions[j]+[0.]
            u[13+2*j]=coefficients[j]+[0.]
        # Compare all six unit-attenuation encodings to the full
        # equation using the same point positions, weights and colors.
        slow=[list(row) for row in u]
        for position,distance in [(53,68),(55,69),(82,84),(85,87),(88,90),(91,93)]:
            slow[position][3]=1.
            slow[distance][:3]=[1.,0.,0.]
        full=execute(source,v,slow)
        for row in (53,55,82,85,88,91):slow[row][3]=.5
        quick=execute(source,v,slow)
        for slot in ('outpos','outcolor','outtex0','outtex1','outtex2'):
            assert struct.pack('<4f',*full[slot])==struct.pack('<4f',*quick[slot]),(slot,count)
        actual=execute(source,v,u)
        def transform(first,w):
            return [sum(weight/255*sum(u[int(bone)+first+r][c]*v[w][c] for c in range(3+(w==0)))
                        for bone,weight in zip(v[6],v[7])) for r in range(3)]
        pos,normal=transform(0,0),transform(24,1)
        rgb=u[52][:3]
        length=math.hypot(*normal)
        for j in range(6):
            row=53+2*j if j<2 else 82+3*(j-2)
            delta=[a-b for a,b in zip(u[row],pos)]
            distance=math.hypot(*delta)
            if length<=1.e-6 or not distance:continue
            diffuse=max(0.,sum(a*b for a,b in zip(normal,delta))/(length*distance))
            spot=1.
            if spots[j]:
                c=max(0.,sum(a*b for a,b in zip(delta,directions[j]))/distance)
                a0,a1,a2=coefficients[j]
                spot=max(0.,a0+a1*c+a2*c*c)
            factor=diffuse*spot/(1+.04*distance+.02*distance**2)
            rgb=[x+factor*d for x,d in zip(rgb,u[row+1])]
        for k in range(3):
            assert abs(actual['outcolor'][k]-v[5][k]/255*min(1.,rgb[k]))<.0002,(count,k,actual['outcolor'][k],v[5][k]/255*min(1.,rgb[k]))
        count+=1
    return count

def alpha_algebra(source,rigid):
    """GX ALPHA0 lit with the colour's lights (u68.w = 1 + ambient alpha, light
    alpha in each colour row's w): alpha = source alpha * min(1, ambient alpha +
    sum of light alpha * the colour's diffuse, distance and spot terms). The
    colour stays bit-identical to the same draw with the alpha unlit (u68.w = 0),
    which keeps the source alpha."""
    count=0
    for v,u,_,_ in inputs():
        v[6]=[float(3*(int(b)//3%4)) for b in v[6]]
        if rigid:v[7]=[255.,0.,0.,0.]
        v[5][3]=float(64+37*count%192)
        u[52][3]=2.
        u[67]=[0.,0.,0.,0.]
        u.append([0.]*4)
        u.extend([[0.,0.,0.,0.]]*10)
        directions=[[0.,0.,1.],[.6,0.,.8],[0.,-1.,0.],[-.48,.6,.64],[1.,0.,0.],[0.,.8,-.6]]
        coefficients=[[0.,-1.5,2.5],[-2.,3.,0.],[.25,.5,.25],[1.,0.,0.],[0.,0.,1.],[-.5,2.,-.5]]
        spots=[(count+j)%3!=0 for j in range(6)]
        alphas=[((count*7+j*3)%11)/10. for j in range(6)]
        ambient=(count%5)/8.
        for j in range(2):
            u[53+2*j]=[2.-j,1.,4.*j-2.,2. if spots[j] else 1.]
            u[54+2*j]=[.3,.2,.1,alphas[j]]
            u[68+j]=[1.,.04,.02,0.]
        u.append([-1.]*4)
        for j in range(2,6):
            u.extend([[2.-j,1.,4.*j-2.,2. if spots[j] else 1.],[.05,.1,.075,alphas[j]],[1.,.04,.02,0.]])
        u.append([0.]*4)
        for j in range(6):
            u[12+2*j]=directions[j]+[0.]
            u[13+2*j]=coefficients[j]+[0.]
        unlit=execute(source,v,u)
        assert unlit['outcolor'][3]==v[5][3]/255 or abs(unlit['outcolor'][3]-v[5][3]/255)<1e-7
        u[68][3]=1.+ambient
        actual=execute(source,v,u)
        assert struct.pack('<3f',*actual['outcolor'][:3])==struct.pack('<3f',*unlit['outcolor'][:3])
        for name in ['outpos','outtex0','outtex1','outtex2']:assert actual[name]==unlit[name],name
        def transform(first,w):
            return [sum(weight/255*sum(u[int(bone)+first+r][c]*v[w][c] for c in range(3+(w==0)))
                        for bone,weight in zip(v[6],v[7])) for r in range(3)]
        pos,normal=transform(0,0),transform(24,1)
        alpha=ambient
        length=math.hypot(*normal)
        for j in range(6):
            row=53+2*j if j<2 else 82+3*(j-2)
            delta=[a-b for a,b in zip(u[row],pos)]
            distance=math.hypot(*delta)
            if length<=1.e-6 or not distance:continue
            diffuse=max(0.,sum(a*b for a,b in zip(normal,delta))/(length*distance))
            spot=1.
            if spots[j]:
                c=max(0.,sum(a*b for a,b in zip(delta,directions[j]))/distance)
                a0,a1,a2=coefficients[j]
                spot=max(0.,a0+a1*c+a2*c*c)
            alpha+=diffuse*spot/(1+.04*distance+.02*distance**2)*alphas[j]
        wanted=v[5][3]/255*min(1.,alpha)
        assert abs(actual['outcolor'][3]-wanted)<.0002,(count,actual['outcolor'][3],wanted)
        count+=1
    return count

def normal_source(source,rigid,limit=95):
    """Coordinates from the normal (INVARIANTS I-PICA-43): rows*(n,1), n the normal the
    palette poses (u63.w = 1) or the vertex's own (2), never normalized; Q included for unit
    0's projection (u67.x = 2, GX MTX3x4). The lighting keeps its own unit normal: colour and
    position are those of the same draw without the coordinates."""
    count=0;longest=0.
    for own in (False,True):
        for lit in (1.,-1.):
            for v,u,rows,_ in inputs():
                u=u[:min(limit,len(u))]
                if rigid:v[7]=[255.,0.,0.,0.]
                if limit>64:u.extend([[0.]*4 for _ in range(11)]+[[-1.]*4]+[[0.]*4 for _ in range(13)]);u[67]=[0.,1.,0.,0.]
                u[52][3]=lit
                u[63]=[0.,0.,0.,0.];plain=execute(source,v,u)
                u[63]=[2.,2.,2.,2. if own else 1.]
                if limit>64:u[67][0]=2.
                actual=execute(source,v,u)
                n=v[1][:3] if own else [sum(weight/255*sum(u[int(bone)+24+r][c]*v[1][c] for c in range(3)) for bone,weight in zip(v[6],v[7])) for r in range(3)]
                longest=max(longest,math.hypot(*n))
                for unit in range(3):
                    taken=rows if limit>64 and not unit else [u[57+2*unit],u[58+2*unit]]
                    wanted=[sum(a*b for a,b in zip(row,n+[1.])) for row in taken]
                    for a,b in zip(actual[f'outtex{unit}'],wanted):assert abs(a-b)<=2e-4*max(1,abs(b)),(own,lit,count,unit,a,b)
                for name in ('outpos','outcolor'):assert struct.pack('<4f',*actual[name])==struct.pack('<4f',*plain[name]),name
                count+=1
    assert longest>1.5,'No normal far from unit length'
    return count

def color_source(source,limit,rigid):
    """UvTransform::colorSource (GX SRTG from COLOR0): (S,T) = rows*(R,G,1) of the lit color."""
    count=0
    for v,u,_,_ in inputs():
        u=u[:limit]
        if rigid:v[7]=[255.,0.,0.,0.]
        u[57]=[.5,.25,-.125,4.];u[58]=[-.25,1.,.5,0.];u[63]=[1.,0.,0.,0.]
        if limit>64:u.extend([[0.]*4 for _ in range(11)]+[[-1.]*4]+[[0.]*4 for _ in range(13)]);u[67]=[0.,0.,0.,0.]
        actual=execute(source,v,u);r,g=actual['outcolor'][:2]
        for a,b in zip(actual['outtex0'][:2],[.5*r+.25*g-.125,-.25*r+g+.5]):assert abs(a-b)<=1e-5,(count,a,b)
        count+=1
    return count

def ambient_from_vertex(source,rigid):
    # Compare against a separate draw with the same ambient passed as a
    # constant instead. Preserve the alpha and every non-color output.
    count=0
    for v,u,_,_ in inputs():
        if rigid:v[7]=[255.,0.,0.,0.]
        u.extend([[0.]*4 for _ in range(11)]+[[-1.]*4]+[[0.]*4 for _ in range(13)])
        rgb=[0.,128.,255.] if count%2==0 else [82.,117.,181.]
        v[5][:3]=rgb
        u[52]=[x/255. for x in rgb]+[1.]
        u[81][3]=.7 if count%3==0 else -1.
        control=execute(source,v,u)
        u[52][:3]=[.99,.08,.31]
        u[81][:2]=[-2.,-2.]
        result=execute(source,v,u)
        for name in ('outpos','outtex0','outtex1','outtex2','outcolor'):
            for x,y in zip(control[name],result[name]):
                assert abs(x-y)<=2e-5*max(1.,abs(y)),(count,name,x,y)
        count+=1
    return count


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--build-dir',type=Path,required=True);p.add_argument('--output',type=Path,required=True);args=p.parse_args()
    out=args.output.resolve();out.mkdir(parents=True,exist_ok=True);general=(NATIVE/'scene_projective.v.pica').read_text();rigid=(NATIVE/'scene_rigid_projective.v.pica').read_text()
    world=scene_algebra(general,False)+scene_algebra(rigid,True)
    spots=spot_algebra(general,False)+spot_algebra(rigid,True)
    alphas=alpha_algebra(general,False)+alpha_algebra(rigid,True)
    ambient_cases=ambient_from_vertex(general,False)+ambient_from_vertex(rigid,True)
    print(f'PASS {ambient_cases} vertex ambient cases')
    full,signs=algebra(general);special,_=algebra(rigid,True);detected=[]
    normals=normal_source(general,False)+normal_source(rigid,True)
    colors=sum(color_source((NATIVE/(name+'.v.pica')).read_text(),95 if 'projective' in name else 64,'rigid' in name) for name in ['scene_uv','scene_rigid_uv','scene_projective','scene_rigid_projective'])
    for name,old,new in [('projective-q','dp4 r5.z, u[66], r14','mov r5.z, k.y'),
        ('position-source','cmp u[67].x, gt, gt','cmp u[67].x, lt, lt'),('affine-w','mov r14.w, k.y','mov r14.w, k.x'),
        ('projective-t','dp4 r5.y, u[65]','dp4 r5.y, u[64]')]:
        assert old in general
        try:algebra(general.replace(old,new))
        except AssertionError:detected.append(name)
        else:raise AssertionError('Undetected projective shader mutation '+name)
    for name,old,new in [('posed-normal','        mov r9.xyz, r1\n','        mov r9.xyz, v1\n'),('own-normal','            mov r9.xyz, v1\n','            mov r9.xyz, r1\n'),
        ('normal-flag','cmp u[63].w, gt, gt, r9.w','cmp u[63].w, ge, ge, r9.w')]:
        assert old in general
        try:normal_source(general.replace(old,new),False)
        except AssertionError:detected.append(name)
        else:raise AssertionError('Undetected normal coordinate mutation '+name)
    for name,old,new in [('lit-alpha-product','            mul r10.w, r10.w, r4.w\n',''),('lit-alpha-clamp','        min r4, k.y, r4\n','        min r4.xyz, k.y, r4\n'),
        ('lit-alpha-ambient','        add r4.w, -k.y, r4.w\n','        mov r4.w, k.x\n'),('lit-alpha-point','mul r2, u[86], r3.x','mul r2.xyz, u[86], r3.x')]:
        assert old in general
        try:alpha_algebra(general.replace(old,new),False)
        except AssertionError:detected.append(name)
        else:raise AssertionError('Undetected lit-alpha shader mutation '+name)
    exact=0
    for v,u,_,_ in inputs():
        u.extend([[0.]*4 for _ in range(11)]+[[-1.]*4]+[[0.]*4 for _ in range(13)])
        v[7]=[255.,0.,0.,0.];a,b=execute(general,v,u),execute(rigid,v,u)
        for name in ['outpos','outcolor','outtex0','outtex1','outtex2']:assert struct.pack('<4f',*a[name])==struct.pack('<4f',*b[name]),name
        exact+=1
    abi={name:binary_abi(args.build_dir/('native_'+name+'.shbin'),95) for name in ['scene_projective','scene_rigid_projective']}
    previous=binary_abi(args.build_dir/'native_scene.shbin')
    for row in abi.values():assert row['constants']==previous['constants'] and row['outputs']==previous['outputs']
    view_bound=2*(3*(2**20)*(2**15)+2**20);projected_bound=2*(3*view_bound*(2**15)+2**20);assert projected_bound<2**62
    files=[NATIVE/name for name in ['scene_projective.v.pica','scene_rigid_projective.v.pica','scene_uv.v.pica','scene_rigid_uv.v.pica']]+[ROOT/'Tools/3ds/test_native_shader.py',Path(__file__).resolve()]
    (out/'receipt.json').write_text(json.dumps({'status':'pass','point_and_fog_cases':world,'spot_cases':spots,'lit_alpha_cases':alphas,'nonlinear_fog_cases':world*4,'weighted_algebra_cases':full,'rigid_algebra_cases':special,'rigid_exact_host_cases':exact,
        'q_output_sign_cases':signs,'normal_source_cases':normals,'color_source_cases':colors,'mutants_detected':detected,'assembled_abi':abi,'conservative_abs_projected_bound':projected_bound,
        'source_sha256':{str(f.relative_to(ROOT)):hashlib.sha256(f.read_bytes()).hexdigest() for f in files},
        'scope':'Finite host float32 position->STQ equations only. Signed/near-zero Q sampling, PICA float24/derivatives/filtering, pixels and physical behavior unproved.'},indent=2)+'\n')
    print(f'PASS {alphas} lit-alpha cases')
    print(f'PASS {spots} spot-light cases, {normals} normal->coordinate cases, {colors} lit-color UV cases')
    print(f'PASS {full+special} position->STQ cases, {exact} rigid parity cases, {len(detected)} mutations and native projective ABI')

if __name__=='__main__':main()
