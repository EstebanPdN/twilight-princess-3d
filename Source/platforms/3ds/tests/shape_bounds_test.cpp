// The pieces a picture leaves out (shape_bounds.hpp) against every vertex they
// have: no triangle of one can show in either eye, whichever way each step of
// the PICA's 24-bit arithmetic falls. The matrices are the game's (joints and
// envelopes over a view, world-sized or not) and hostile ones: scaled,
// mirrored, near-singular, flattened, sheared, behind the eye, not finite.
#include "shape_bounds.hpp"
#include <cstdio>
#include <vector>
#undef NDEBUG
#include <cassert>
#pragma STDC FP_CONTRACT OFF // The ARM11 has no fused multiply-add.

using namespace dusk::pica;
namespace visibility=dusk::pica::visibility;
using unseen::Sides;

static unsigned seed=2112;
static float rnd(){seed=seed*1664525u+1013904223u;return float(int(seed>>16)-32768)/32768.f;}
static float rndAbs(){return std::abs(rnd());}
static unsigned pick(unsigned n){return unsigned(rndAbs()*float(n))%n;}

struct Affine34 {float v[3][4]{};};
static Affine34 turned(){
    const float a=rnd()*3.2f,b=rnd()*1.5f,ca=std::cos(a),sa=std::sin(a),cb=std::cos(b),sb=std::sin(b);
    return {{{ca,0,sa,0},{sb*sa,cb,-sb*ca,0},{-cb*sa,sb,cb*ca,0}}};
}
// A joint's matrix but for its place.
static Affine34 joint(unsigned kind){
    auto m=turned();
    const auto columns=[&](float x,float y,float z){for(auto& r:m.v){r[0]*=x;r[1]*=y;r[2]*=z;}};
    const float s=std::pow(10.f,rnd()*2);
    switch(kind){
    case 0:break;
    case 1:columns(s,s,s);break;
    case 2:columns(-s,s,s);break;                                 // mirrored
    case 3:columns(1,std::pow(10.f,-3-rndAbs()*5),1);break;       // near-singular
    case 4:columns(s,rndAbs()*3,-rndAbs()*20);break;
    case 5:for(auto& r:m.v)for(unsigned j=0;j<3;++j)r[j]=rnd()*3;break; // any
    default:columns(0,0,pick(2)?0.f:1.f);                         // flattened to a line or a point
    }
    return m;
}
// As MTXConcat and joint_table.hpp compose them: 32-bit floats.
static Affine34 concat(const Affine34& a,const Affine34& b){
    Affine34 out;
    for(unsigned i=0;i<3;++i)for(unsigned j=0;j<4;++j)
        out.v[i][j]=a.v[i][0]*b.v[0][j]+a.v[i][1]*b.v[1][j]+a.v[i][2]*b.v[2][j]+(j==3?a.v[i][3]:0.f);
    return out;
}

// All a value of the PICA can be when every step of its arithmetic misses by
// up to one part in 2^16, up or down.
struct F24 {
    double lo{},hi{};
    static F24 of(double v){return F24{v,v}.step();}
    F24 step()const{constexpr double e=1./65536;return {lo-std::abs(lo)*e,hi+std::abs(hi)*e};}
    friend F24 operator+(F24 a,F24 b){return F24{a.lo+b.lo,a.hi+b.hi}.step();}
    friend F24 operator*(F24 a,F24 b){
        const double p[4]{a.lo*b.lo,a.lo*b.hi,a.hi*b.lo,a.hi*b.hi};
        return F24{*std::min_element(p,p+4),*std::max_element(p,p+4)}.step();
    }
};
static double cut(double v){ // Toward zero, 16 bits after the first.
    if(v==0)return v;
    int e;const double f=std::frexp(v,&e);
    return std::ldexp(std::trunc(f*131072),e-17);
}
// The vertex program (scene.v.pica) for a vertex of one whole matrix.
template<class T,class Of> static void clipOf(const float (&m)[3][4],const float* p,const Row* rows,unsigned n,T* out,Of of){
    const T weight=of(255.)*of(1./255);
    T eye[4];
    for(unsigned i=0;i<3;++i)eye[i]=(of(m[i][0])*of(p[0])+of(m[i][1])*of(p[1])+of(m[i][2])*of(p[2])+of(m[i][3])*of(1.))*weight;
    eye[3]=of(1.);
    for(unsigned k=0;k<n;++k)out[k]=of(rows[k][0])*eye[0]+of(rows[k][1])*eye[1]+of(rows[k][2])*eye[2]+of(rows[k][3])*eye[3];
}
struct Cut { // A double whose every operation is cut to 24 bits.
    double v{};
    static Cut of(double v){return {cut(v)};}
    friend Cut operator+(Cut a,Cut b){return {cut(a.v+b.v)};}
    friend Cut operator*(Cut a,Cut b){return {cut(a.v*b.v)};}
};

struct Piece {
    std::vector<Vertex> vertices;
    std::vector<Affine34> matrices; // As the game keeps them.
    std::vector<std::uint16_t> palette;
    std::vector<unseen::Box> boxes;
    Affine34 base;bool based{};
    Matrix rows{};bool stereo{};float separation{},convergence{};

    const float (*view()const)[4]{return based?base.v:nullptr;}
    Sides sides()const{return stereo?Sides(rows,separation,convergence):Sides(rows);}
    const float (*matrix(unsigned id)const)[4]{return id&&id<=matrices.size()?matrices[id-1].v:nullptr;}
    bool hidden(const Sides& s,std::span<const unseen::Box> b)const{
        return s.hides(b,palette,view(),[&](unsigned id){return matrix(id);});
    }
    bool hidden()const{return hidden(sides(),boxes);}
    // The side planes every vertex lies beyond (the bits of Sides): exactly;
    // as the PICA would have it, each step cut; and for sure.
    struct Beyond {unsigned exact=63,cut=63,sure=63;};
    Beyond beyond()const{
        Beyond all;
        const Row clip[4]{rows[0],rows[1],visibility::leftRow(rows,separation,convergence),rows[3]};
        std::vector<Affine34> record;
        for(const auto& m:matrices)record.push_back(based?concat(base,m):m);
        for(const auto& v:vertices){
            const unsigned id=palette[v.boneRows[0]/3];
            const float* p=v.position.data();
            double at[3];
            for(unsigned i=0;i<3;++i){const auto& r=matrices[id-1].v[i];at[i]=double(r[0])*p[0]+double(r[1])*p[1]+double(r[2])*p[2]+r[3];}
            if(based){
                double eye[3];
                for(unsigned i=0;i<3;++i)eye[i]=base.v[i][0]*at[0]+base.v[i][1]*at[1]+base.v[i][2]*at[2]+base.v[i][3];
                std::copy(eye,eye+3,at);
            }
            double c[4];
            for(unsigned k=0;k<4;++k)c[k]=clip[k][0]*at[0]+clip[k][1]*at[1]+clip[k][2]*at[2]+clip[k][3];
            Cut t[4];clipOf(record[id-1].v,p,clip,4,t,Cut::of);
            F24 f[4];clipOf(record[id-1].v,p,clip,4,f,F24::of);
            Beyond b{0,0,0};
            for(unsigned k=0;k<3;++k){
                b.exact|=(unsigned(c[k]>c[3])|unsigned(-c[k]>c[3])<<1)<<2*k;
                b.cut|=(unsigned(t[k].v>t[3].v)|unsigned(-t[k].v>t[3].v)<<1)<<2*k;
                b.sure|=(unsigned(f[k].lo>f[3].hi)|unsigned(-f[k].hi>f[3].hi)<<1)<<2*k;
            }
            all.exact&=b.exact;all.cut&=b.cut;all.sure&=b.sure;
        }
        return all;
    }
    // Whether a picture may show some of it: the right eye, the left one.
    bool right(unsigned beyond)const{return !(beyond&15);}
    bool left(unsigned beyond)const{return stereo&&!(beyond&51);}
    bool shows(unsigned beyond)const{return right(beyond)||left(beyond);}
};

// The game's camera as the PICA takes it (y is the LCD's horizontal axis from
// GX's -x, w = -z) at 8 to 80 degrees, some with the shifted centre of a wide
// picture.
static void lens(Piece& p,unsigned kind){
    const float cot=1.f/std::tan((4+36*rndAbs())*3.14159265f/180),n=1+rndAbs()*20,f=2e4f+rndAbs()*2e5f;
    p.rows={Row{0,cot,kind==1?rnd()*.3f:0.f,0},Row{-cot*.6f,0,kind==1?rnd()*.3f:0.f,0},Row{0,0,n/(f-n),f*n/(f-n)},Row{0,0,-1,0}};
    if(kind==2)p.rows={Row{0,.004f,0,rnd()*.2f},Row{-.0025f,0,0,rnd()*.2f},Row{0,0,.0001f,0},Row{0,0,0,1}}; // no perspective
    if(kind==3)for(auto& r:p.rows)for(auto& x:r)x=rnd()*(pick(3)?1.f:50.f);
}
// `remote`: small, a few units from the eye, with the world's origin millions
// of units away (the largest field reaches 200,000): there the 32-bit products
// of a matrix cancel to more than the 24-bit steps miss.
static Piece make(bool remote=false){
    Piece p;
    lens(p,pick(8)<5?0:1+pick(3));
    p.stereo=pick(3)==0;p.separation=pick(8)?rndAbs()*.2f:0.f;p.convergence=20+rndAbs()*1180;
    p.based=remote||pick(2);
    const float world=remote?4e6f:std::pow(10.f,2+rndAbs()*3.5f);
    if(p.based){p.base=turned();for(auto& r:p.base.v)r[3]=rnd()*world;}
    const unsigned count=pick(3)?1+pick(paletteSize):1;
    // Around a point somewhere near the view, before the eye or behind it.
    const float depth=remote?5+rndAbs()*10:std::pow(10.f,1+rndAbs()*3)*(pick(6)?1.f:-1.f),wide=std::abs(depth)*1.6f;
    const float place[3]{rnd()*wide,rnd()*wide,-depth},apart=remote?1.f:std::pow(10.f,rndAbs()*2.7f);
    for(unsigned n=0;n<count;++n){
        auto m=joint(pick(3)?0:pick(7));
        double at[3];
        for(unsigned i=0;i<3;++i)at[i]=place[i]+rnd()*apart;
        if(p.based){ // Back through the view's rotation.
            for(unsigned i=0;i<3;++i)at[i]-=p.base.v[i][3];
            for(unsigned i=0;i<3;++i)m.v[i][3]=float(p.base.v[0][i]*at[0]+p.base.v[1][i]*at[1]+p.base.v[2][i]*at[2]);
        }else for(unsigned i=0;i<3;++i)m.v[i][3]=float(at[i]);
        p.matrices.push_back(m);
    }
    for(unsigned n=0;n<count;++n)p.palette.push_back(std::uint16_t(1+(n*7+3)%count*(count%7?1:0)+(count%7?0:n)));
    const float size=remote?1.f:std::pow(10.f,rndAbs()*2.5f),off=remote||pick(2)?0.f:rnd()*(pick(4)?100.f:2e4f);
    for(unsigned slot=0;slot<count;++slot){
        if(count>1&&!pick(8))continue; // A matrix no vertex follows.
        const float at[3]{off+rnd()*size,off*.7f+rnd()*size,-off*.2f+rnd()*size};
        for(unsigned k=1+pick(8);k;--k){
            Vertex v;
            for(unsigned j=0;j<3;++j)v.position[j]=at[j]+(pick(3)?rnd():pick(2)?1.f:-1.f)*size*.5f;
            v.boneRows[0]=std::uint8_t(3*slot);
            p.vertices.push_back(v);
        }
    }
    if(p.vertices.empty())p.vertices.emplace_back();
    p.boxes.resize(count);
    unseen::build(p.boxes,std::as_bytes(std::span(p.vertices)).data(),unsigned(p.vertices.size()));
    return p;
}
// Moves the whole piece until its vertex nearest to the view is `gap` beyond
// one side plane of the right eye.
static void graze(Piece& p,unsigned plane,double gap){
    const Row& r=p.rows[plane/2];const Row& w=p.rows[3];
    const double s=plane&1?-1:1,n[3]{s*r[0]-w[0],s*r[1]-w[1],s*r[2]-w[2]},length=n[0]*n[0]+n[1]*n[1]+n[2]*n[2];
    if(length<1e-9)return;
    double least=1e300;
    for(const auto& v:p.vertices){
        const auto m=p.matrices[p.palette[v.boneRows[0]/3]-1];
        const auto full=p.based?concat(p.base,m):m;
        double d=s*r[3]-w[3];
        for(unsigned i=0;i<3;++i)d+=n[i]*(double(full.v[i][0])*v.position[0]+double(full.v[i][1])*v.position[1]+double(full.v[i][2])*v.position[2]+full.v[i][3]);
        least=std::min(least,d);
    }
    for(auto& m:p.matrices)for(unsigned i=0;i<3;++i){
        const double k=(gap-least)/length;
        m.v[i][3]+=float(p.based?k*(p.base.v[0][i]*n[0]+p.base.v[1][i]*n[1]+p.base.v[2][i]*n[2]):k*n[i]);
    }
}

static void pieces(){
    unsigned out=0,found=0,twoEyes=0,behind=0,many=0,grazing=0;
    // Controls: what a weaker test would leave out although it shows.
    unsigned thin=0,oneEye=0,anyPlane=0,noMargin=0;
    for(unsigned k=0;k<400000;++k){
        const bool remote=k%4==1,close=k%4==0||remote;
        auto p=make(remote);
        if(close)graze(p,pick(4),remote?rnd()*2.:(pick(4)?1.:-1.)*std::pow(10.,-4+5*rndAbs()));
        const auto sides=p.sides();
        const bool hidden=p.hidden();
        const auto b=p.beyond();
        assert(!hidden||!p.shows(b.sure)); // The one promise.
        const bool shows=p.shows(b.exact);
        out+=!shows&&!remote; // Remote ones lie within their margin.
        if(hidden&&!remote){
            ++found;
            twoEyes+=p.stereo;many+=p.vertices.size()>8;grazing+=close;
            bool back=true;
            for(const auto& v:p.vertices){
                const auto m=p.matrices[p.palette[v.boneRows[0]/3]-1];
                const auto full=p.based?concat(p.base,m):m;
                back=back&&full.v[2][0]*v.position[0]+full.v[2][1]*v.position[1]+full.v[2][2]*v.position[2]+full.v[2][3]>0;
            }
            behind+=back;
        }
        noMargin+=!shows&&p.shows(b.cut);
        if(!shows)continue;
        auto centres=p.boxes;
        for(auto& box:centres)if(!box.empty())box.half={};
        thin+=p.hidden(sides,centres);
        if(p.stereo)oneEye+=p.hidden(Sides(p.rows),p.boxes);
        bool each=true;
        for(unsigned n=0;n<p.boxes.size();++n)
            each=each&&(p.boxes[n].empty()||sides.hide(sides.beyond(p.boxes[n],p.matrix(p.palette[n]),p.view(),sides.all)));
        anyPlane+=each;
    }
    std::printf("shape bounds: %u of 300000 pieces out of view, %u found (%u in 3D, %u behind the eye, %u of many vertices, %u at a plane); "
                "wrong without extent %u, one eye %u, any plane %u, no margin %u\n",
                out,found,twoEyes,behind,many,grazing,thin,oneEye,anyPlane,noMargin);
    assert(out>100000&&found*10>out*8&&twoEyes>10000&&behind>5000&&many>10000&&grazing>10000);
    assert(thin>1000&&oneEye>50&&anyPlane>1000&&noMargin>100);
}
// Matrices with a number that is none, or too large for one, hide nothing;
// nor does a matrix the game cannot name.
static void broken(){
    constexpr float inf=std::numeric_limits<float>::infinity(),nan=std::numeric_limits<float>::quiet_NaN();
    unsigned tried=0;
    while(tried<20000){
        auto p=make();
        if(!p.hidden())continue;
        ++tried;
        const unsigned slot=[&]{unsigned n=pick(unsigned(p.boxes.size()));while(p.boxes[n].empty())n=(n+1)%unsigned(p.boxes.size());return n;}();
        const float bad=pick(3)?pick(2)?inf:-inf:nan;
        auto q=p;
        q.matrices[q.palette[slot]-1].v[pick(3)][pick(4)]=bad;
        // Later boxes need no look once one of them may show.
        assert(!q.hidden());
        if(p.based){q=p;q.base.v[pick(3)][pick(4)]=bad;assert(!q.hidden());}
        q=p;q.rows[3][pick(4)]=bad;assert(!q.hidden());
        q=p;q.palette[slot]=pick(2)?0:std::uint16_t(q.matrices.size()+1);assert(!q.hidden());
        q=p;q.palette.resize(slot);assert(!q.hidden());
    }
    Piece none;
    none.rows={Row{0,1,0,0},Row{1,0,0,0},Row{},Row{0,0,-1,0}};
    assert(!none.hidden()); // A mesh without boxes.
}
static void tables(){
    for(unsigned k=0;k<3000;++k){
        const unsigned slots=1+pick(paletteSize);
        std::vector<Vertex> v(1+pick(60));
        for(auto& x:v){for(auto& c:x.position)c=rnd()*std::pow(10.f,rnd()*4);x.boneRows[0]=std::uint8_t(3*pick(slots));}
        std::vector<unseen::Box> boxes(slots);
        unseen::build(boxes,std::as_bytes(std::span(v)).data(),unsigned(v.size()));
        for(unsigned n=0;n<slots;++n){
            float lo[3]{FLT_MAX,FLT_MAX,FLT_MAX},hi[3]{-FLT_MAX,-FLT_MAX,-FLT_MAX};bool any=false;
            for(const auto& x:v)if(x.boneRows[0]==3*n){any=true;for(unsigned j=0;j<3;++j){lo[j]=std::min(lo[j],x.position[j]);hi[j]=std::max(hi[j],x.position[j]);}}
            assert(any!=boxes[n].empty());
            for(unsigned j=0;any&&j<3;++j){
                const float slack=(std::abs(lo[j])+std::abs(hi[j]))*1.2e-7f;
                assert(std::abs(boxes[n].centre[j]-boxes[n].half[j]-lo[j])<=slack&&std::abs(boxes[n].centre[j]+boxes[n].half[j]-hi[j])<=slack);
            }
        }
        // One matrix: the renderer's own blocks give the same box.
        for(auto& x:v)x.boneRows[0]=0;
        std::vector<std::uint16_t> order(3*v.size()+3*pick(100));
        for(unsigned n=0;n<order.size();++n)order[n]=std::uint16_t(n%v.size());
        std::vector<visibility::Box> blocks(visibility::count(unsigned(order.size())));
        visibility::build(blocks.data(),std::as_bytes(std::span(v)),std::as_bytes(std::span(order)));
        unseen::Box one;
        unseen::build({&one,1},std::as_bytes(std::span(v)).data(),unsigned(v.size()));
        const auto all=unseen::around(blocks);
        assert(all.centre==one.centre&&all.half==one.half);
    }
    unseen::Boxes store;
    assert(store.of(0).empty()&&!store.reserve(3,0)&&!store.reserve(3,70000)&&store.of(2).empty());
    assert(store.reserve(3,5));
    const unsigned counts[3]{2,0,3};
    for(unsigned n=0;n<3;++n)for(auto& b:store.next(counts[n]))b.centre={float(n),1,2};
    for(unsigned n=0;n<3;++n){assert(store.of(n).size()==counts[n]);for(const auto& b:store.of(n))assert(b.centre[0]==float(n));}
    store.clear();assert(store.of(0).empty());
    unseen::Pieces p;
    for(unsigned n:{0u,31u,32u,127u,128u,4000u})p.add(n);
    assert(p.count==4&&p.has(0)&&p.has(31)&&p.has(32)&&p.has(127)&&!p.has(1)&&!p.has(128)&&!p.has(4000));
}
int main(){tables();pieces();broken();}
