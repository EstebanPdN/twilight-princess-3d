#pragma once
#include "mesh_visibility.hpp"
#include "zero_uv.hpp"
#include <bit>
#include <cfloat>
#include <cstdlib>
#include <limits>
#include <memory>
#include <utility>

// The pieces of a model that no pixel of a picture can show, found by the
// game thread before it records them (GameDraw::outOfView).
//
// A record costs the game thread about 34 us and the draw worker 40, and the
// PICA runs its vertices whether they show or not. The renderer's own boxes
// (mesh_visibility.hpp) come after the first of the three and know meshes of
// one matrix alone: in a cutscene Link's 91 draws went out in every picture
// that did not show him.
//
// Every vertex of the bank follows one matrix of its palette whole, be it a
// joint's or an envelope's (GeometryInfo::rigidFirst). So a mesh has one box
// for each palette entry, in that matrix's own space, and nothing of a piece
// shows when all of its boxes lie beyond the same side plane of the view.
namespace dusk::pica::unseen {
using Affine=const float (*)[4]; // Three rows, as the game keeps a matrix.

struct Box {
    std::array<float,3> centre{},half{-1,0,0};
    bool empty()const{return half[0]<0;} // No vertex follows this matrix.
    static Box between(const std::array<float,3>& lo,const std::array<float,3>& hi) {
        Box b;
        if(lo[0]>hi[0])return b;
        for(unsigned i=0;i<3;++i){b.centre[i]=.5f*lo[i]+.5f*hi[i];b.half[i]=.5f*hi[i]-.5f*lo[i];}
        return b;
    }
};
static_assert(sizeof(Box)==24);

// One box a palette entry (one at least), from resident vertices. A row past
// the last entry, which no bank has, counts as that entry's.
inline void build(std::span<Box> boxes,const std::byte* vertices,unsigned count) {
    const auto last=unsigned(boxes.size())-1;
    for(auto& b:boxes){b.centre.fill(FLT_MAX);b.half.fill(-FLT_MAX);} // Lowest and highest, until all are seen.
    for(;count;--count,vertices+=sizeof(Vertex)) {
        float x[3];
        std::memcpy(x,vertices,sizeof x);
        auto& b=boxes[std::min(last,std::to_integer<unsigned>(vertices[offsetof(Vertex,boneRows)])/3)];
        for(unsigned i=0;i<3;++i){b.centre[i]=std::min(b.centre[i],x[i]);b.half[i]=std::max(b.half[i],x[i]);}
    }
    for(auto& b:boxes)b=Box::between(b.centre,b.half);
}
// The one box of a mesh whose blocks of indices have theirs.
inline Box around(std::span<const visibility::Box> blocks) {
    auto all=blocks[0];
    for(const auto& b:blocks)for(unsigned i=0;i<3;++i){all.lo[i]=std::min(all.lo[i],b.lo[i]);all.hi[i]=std::max(all.hi[i],b.hi[i]);}
    return Box::between(all.lo,all.hi);
}

// Which way the triangles of a small mesh of one matrix look, in its own space:
// each normal (cross of its first two sides) lies in a cone around `axis`.
// Link's eyes and brows are such meshes, four of his sixteen draws, and the
// camera is behind him most of the time: the PICA turns every triangle down.
struct Facing {
    std::array<float,3> axis{};float sine{1}; // Of the cone's half angle; 1: the mesh has no use for it.
    static constexpr unsigned maxIndices=384;static constexpr float widest=.9f;
    // The texels and vertices of a ready model are not checked when it is read:
    // an index past the last vertex leaves the mesh without a cone.
    static Facing of(const std::byte* vertices,std::size_t stride,unsigned points,const std::byte* indices,unsigned count) {
        const auto normal=[&](unsigned first,std::array<float,3>& n) {
            float p[3][3];
            for(unsigned k=0;k<3;++k){
                std::uint16_t at;std::memcpy(&at,indices+2*(first+k),2);
                std::memcpy(p[k],vertices+at*stride,sizeof p[k]);
            }
            float u[3],v[3];
            for(unsigned i=0;i<3;++i){u[i]=p[1][i]-p[0][i];v[i]=p[2][i]-p[0][i];}
            n={u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]};
            const float size=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
            if(!(size>0))return false; // It draws nothing.
            for(auto& x:n)x/=size;
            return true;
        };
        Facing f;std::array<float,3> n;
        if(!count||count>maxIndices)return f;
        for(unsigned i=0;i<count;++i){
            std::uint16_t at;std::memcpy(&at,indices+2*i,2);
            if(at>=points)return f;
        }
        for(unsigned i=0;i+2<count;i+=3)if(normal(i,n))for(unsigned k=0;k<3;++k)f.axis[k]+=n[k];
        const float size=std::sqrt(f.axis[0]*f.axis[0]+f.axis[1]*f.axis[1]+f.axis[2]*f.axis[2]);
        if(!(size>1e-3f))return f;
        for(auto& x:f.axis)x/=size;
        float least=1;
        for(unsigned i=0;i+2<count;i+=3)if(normal(i,n))least=std::min(least,n[0]*f.axis[0]+n[1]*f.axis[1]+n[2]*f.axis[2]);
        const float sine=least>0?std::sqrt(std::max(0.f,1-least*least)):1.f;
        if(sine<widest)f.sine=sine+.01f;
        return f;
    }
    // Seen from the origin of the space `m` leads to (through `base`): 1 when
    // every triangle turns counterclockwise, -1 when every one turns clockwise,
    // 0 when neither is certain. `b`: the mesh's box.
    int seen(const Box& b,Affine m,Affine base)const {
        if(!(sine<1)||b.empty()||!m)return 0;
        float r[3][4];
        for(unsigned i=0;i<3;++i)for(unsigned j=0;j<4;++j)
            r[i][j]=base?base[i][0]*m[0][j]+base[i][1]*m[1][j]+base[i][2]*m[2][j]+(j==3?base[i][3]:0.f):m[i][j];
        const auto column=[&](unsigned i,unsigned j){return r[0][i]*r[0][j]+r[1][i]*r[1][j]+r[2][i]*r[2][j];};
        // A turn and one scale: the normals turn with it, and none is mirrored.
        const float size=column(0,0),slack=.01f*size;
        if(!(std::abs(column(1,1)-size)<slack&&std::abs(column(2,2)-size)<slack&&std::abs(column(0,1))<slack&&
             std::abs(column(0,2))<slack&&std::abs(column(1,2))<slack))return 0;
        if(!(r[0][0]*(r[1][1]*r[2][2]-r[1][2]*r[2][1])-r[0][1]*(r[1][0]*r[2][2]-r[1][2]*r[2][0])+r[0][2]*(r[1][0]*r[2][1]-r[1][1]*r[2][0])>0))return 0;
        const auto dot=[](const float* x,const float* y){return x[0]*y[0]+x[1]*y[1]+x[2]*y[2];};
        const float at[3]{dot(r[0],b.centre.data())+r[0][3],dot(r[1],b.centre.data())+r[1][3],dot(r[2],b.centre.data())+r[2][3]};
        const float turned[3]{dot(r[0],axis.data()),dot(r[1],axis.data()),dot(r[2],axis.data())};
        // A corner lies within the box's half diagonal of its centre, a normal
        // within the cone of its axis: both turn the product by no more than this.
        const float scale=std::sqrt(size),along=dot(turned,at);
        const float least=scale*(sine*std::sqrt(dot(at,at))+scale*std::sqrt(dot(b.half.data(),b.half.data())))*1.03f;
        return along<-least?1:along>least?-1:0;
    }
};
// The boxes of a resident model, in one malloc'd block: where each mesh's
// start, then all of them. A mesh without any is always recorded.
class Boxes {
public:
    Boxes()=default;~Boxes(){clear();}
    Boxes(Boxes&& o) noexcept:starts(std::exchange(o.starts,nullptr)),boxes(o.boxes),facings(std::exchange(o.facings,nullptr)){}
    Boxes& operator=(Boxes&& o) noexcept {std::swap(starts,o.starts);std::swap(boxes,o.boxes);std::swap(facings,o.facings);return *this;}
    void clear(){std::free(starts);std::free(facings);starts=nullptr;facings=nullptr;}
    // Which way mesh `mesh` of `meshes` looks; most models have none to keep.
    void face(unsigned mesh,unsigned meshes,const Facing& f) {
        if(!(f.sine<1))return;
        if(!facings){
            facings=static_cast<Facing*>(std::malloc(meshes*sizeof(Facing)));
            if(!facings)return;
            std::uninitialized_fill_n(facings,meshes,Facing{});
        }
        facings[mesh]=f;
    }
    const Facing* facing(unsigned mesh)const{return facings&&facings[mesh].sine<1?facings+mesh:nullptr;}
    // Room for `total` boxes; next() then takes each mesh's, in order.
    bool reserve(unsigned meshes,unsigned total) {
        clear();
        if(!total||total>std::numeric_limits<std::uint16_t>::max())return false;
        const std::size_t head=((meshes+1)*sizeof(std::uint16_t)+alignof(Box)-1)/alignof(Box)*alignof(Box);
        auto* block=static_cast<std::byte*>(std::malloc(head+total*sizeof(Box)));
        if(!block)return false;
        starts=reinterpret_cast<std::uint16_t*>(block);boxes=reinterpret_cast<Box*>(block+head);
        starts[0]=0;filled=0;
        return true;
    }
    std::span<Box> next(unsigned count) {
        const std::span<Box> mine{boxes+starts[filled],count};
        starts[filled+1]=std::uint16_t(starts[filled]+count);++filled;
        return mine;
    }
    std::span<const Box> of(unsigned mesh)const {
        if(!starts)return {};
        return {boxes+starts[mesh],std::size_t(starts[mesh+1]-starts[mesh])};
    }
private:
    std::uint16_t* starts{};Box* boxes{};unsigned filled{};Facing* facings{};
};

// The side planes of a pass, as its draws take them (game::applyCamera), a
// bit each: 0 and 1 clip x's, 2 and 3 clip y's, 4 and 5 those of the left
// eye's y in a 3D picture.
struct Sides {
    std::array<Row,3> side;
    Row w;
    unsigned all=15;
    explicit Sides(const Matrix& rows):side{rows[0],rows[1],Row{}},w(rows[3]){}
    Sides(const Matrix& rows,float separation,float convergence):Sides(rows) {
        side[2]=visibility::leftRow(rows,separation,convergence);all=63;
    }
    // The planes a point of view space lies beyond, without a margin.
    unsigned beyond(const float* at)const {
        const auto value=[&](const Row& r){return r[0]*at[0]+r[1]*at[1]+r[2]*at[2]+r[3];};
        const float depth=value(w);
        unsigned found=0;
        for(unsigned k=0;k<6;k+=2){
            const float v=value(side[k/2]);
            found|=(unsigned(v>depth)|unsigned(-v>depth)<<1)<<k;
        }
        return found&all;
    }
    // Nothing beyond these planes shows. The eyes share clip x; a piece
    // beyond a plane of y must be beyond one of either eye's.
    bool hide(unsigned planes)const {
        return planes&3||(planes&12&&(all==15||planes&48));
    }
    // The planes, of those asked, that a whole box lies beyond. `m` takes the
    // box where `base` leads to view space; null: `m` already does.
    //
    // d is the box centre's distance to a plane in clip space, `reach` how far
    // the box goes from there towards the view. The PICA works in 24-bit
    // floats: with every input, product and sum of the two transforms cut off,
    // a clip position is within 17 x 2^-16 of the absolute products behind it,
    // before any cancels. Those of a vertex are at most |at| + 2 x spread, and
    // 2^-9 (mesh_visibility.hpp's) is seven times the bound. The record's
    // matrix is base x m in 32-bit floats, whose world-sized products cancel
    // first: that and this function's own arithmetic stay within 14 x 2^-24 of
    // `far`, and 2^-19 is twice that. A NaN or an infinity never compares
    // below zero.
    unsigned beyond(const Box& b,Affine m,Affine base,unsigned asked)const {
        const auto dot=[](const float* r,const float* v){return r[0]*v[0]+r[1]*v[1]+r[2]*v[2];};
        // Signs as integers: a float compare on the VFP11 waits for its flags.
        const auto negative=[](float x){return std::bit_cast<std::uint32_t>(x)>>31;};
        const float* c=b.centre.data();
        float at[3]{dot(m[0],c)+m[0][3],dot(m[1],c)+m[1][3],dot(m[2],c)+m[2][3]};
        if(base) {
            const float x=dot(base[0],at)+base[0][3],y=dot(base[1],at)+base[1][3],z=dot(base[2],at)+base[2][3];
            at[0]=x;at[1]=y;at[2]=z;
        }
        const float depth=dot(w.data(),at)+w[3];
        float d[6];
        unsigned found=0;
        for(unsigned k=0;k<6;k+=2)if(asked>>k&3) {
            const float v=dot(side[k/2].data(),at)+side[k/2][3];
            d[k]=depth-v;d[k+1]=depth+v;
            found|=(negative(d[k])|negative(d[k+1])<<1)<<k;
        }
        found&=asked;
        if(!found)return 0; // The centre may show, as most do.
        const float* h=b.half.data();
        const float size[3]{std::abs(c[0])+h[0],std::abs(c[1])+h[1],std::abs(c[2])+h[2]};
        float near[3],far[3];
        const auto absolute=[](const float* r,const float* v){return std::abs(r[0])*v[0]+std::abs(r[1])*v[1]+std::abs(r[2])*v[2];};
        const float spread[3]{absolute(m[0],size),absolute(m[1],size),absolute(m[2],size)};
        const float world[3]{spread[0]+std::abs(m[0][3]),spread[1]+std::abs(m[1][3]),spread[2]+std::abs(m[2][3])};
        for(unsigned i=0;i<3;++i) {
            near[i]=std::abs(at[i])+2*(base?absolute(base[i],spread):spread[i]);
            far[i]=base?absolute(base[i],world)+std::abs(base[i][3]):world[i];
        }
        for(unsigned k=0;k<6;++k)if(found>>k&1) {
            const Row& r=side[k/2];
            const float s=k&1?1.f:-1.f;
            float n[3]{w[0]+s*r[0],w[1]+s*r[1],w[2]+s*r[2]};
            const float sum[3]{std::abs(w[0])+std::abs(r[0]),std::abs(w[1])+std::abs(r[1]),std::abs(w[2])+std::abs(r[2])};
            if(base) {
                const float x=n[0]*base[0][0]+n[1]*base[1][0]+n[2]*base[2][0];
                const float y=n[0]*base[0][1]+n[1]*base[1][1]+n[2]*base[2][1];
                const float z=n[0]*base[0][2]+n[1]*base[1][2]+n[2]*base[2][2];
                n[0]=x;n[1]=y;n[2]=z;
            }
            float reach=0;
            for(unsigned j=0;j<3;++j)reach+=std::abs(n[0]*m[0][j]+n[1]*m[1][j]+n[2]*m[2][j])*h[j];
            const float margin=(dot(sum,near)+std::abs(w[3])+std::abs(r[3]))*(1.f/512)+dot(sum,far)*(1.f/524288)+.01f;
            if(!(d[k]+reach+margin<0))found&=~(1u<<k);
        }
        return found;
    }
    // Whether nothing of a piece shows. `matrix(id)`: where the game has the
    // matrix of a palette entry, null when that is not known.
    template<class Matrices>
    bool hides(std::span<const Box> boxes,std::span<const std::uint16_t> palette,Affine base,Matrices&& matrix)const {
        unsigned planes=all;
        for(unsigned n=0;n<boxes.size();++n) {
            if(boxes[n].empty())continue;
            const Affine m=n<palette.size()?matrix(palette[n]):nullptr;
            if(!m)return false;
            planes=beyond(boxes[n],m,base,planes);
            if(!hide(planes))return false;
        }
        return !boxes.empty();
    }
};

// Pieces of one shape by their place in its draw order. Those past
// maxShapeParts are always recorded.
struct Pieces {
    std::array<std::uint32_t,maxShapeParts/32> bits{};
    unsigned count{};
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    unsigned triangles{};bool skinned{}; // One of them has several matrices.
#endif
    bool has(unsigned n)const{return n<maxShapeParts&&bits[n/32]>>(n%32)&1;}
    void add(unsigned n){if(n<maxShapeParts){bits[n/32]|=1u<<(n%32);++count;}}
};

#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
// DLUNSEEN, in the order it prints them.
struct Counts {
    unsigned shapes{};             // Queued with their matrices known; of them:
    unsigned rigid{},skinned{};    // left out whole, of one matrix a piece or of more;
    unsigned casters{};            // out of view, recorded for their shadow.
    unsigned triangles{},pieces{}; // Left out, with shapes in part and batch models.
    unsigned vertices{},wrong{};   // Verified, and in view.
};
struct Trial {
    // 0 records everything (the control), 1 is every build's way, 2 also poses
    // each vertex of what it leaves out as the record would have and counts
    // those a picture could show. `boot`: unseen.txt's, for runs without A/B.
    unsigned mode{1},boot{1};
    // Since the A/B block began, since the last report, of a sampled picture.
    Counts block{},recent{},picture{};
    void add(unsigned Counts::* what,unsigned n=1){for(auto* c:{&block,&recent,&picture})c->*what+=n;}
    void leftOut(const Pieces& p){add(&Counts::triangles,p.triangles);add(&Counts::pieces,p.count);}
    void shape(const Pieces& p,bool whole,bool casting){
        add(&Counts::shapes);
        if(whole)add(casting?&Counts::casters:p.skinned?&Counts::skinned:&Counts::rigid);
        if(!casting)leftOut(p);
    }
    // A piece shows nothing when each eye has a plane all its vertices are
    // beyond. One without a vertex in view may still cross it: counts as one.
    void check(const Sides& sides,const Palette& palette,const std::byte* vertices,const GeometryInfo& info){
        const std::size_t stride=info.zeroUV?zero_uv::stride:sizeof(Vertex);
        unsigned together=sides.all,shown=0;
        for(unsigned n=0;n<info.vertices;++n,vertices+=stride){
            float p[3],at[3];
            std::memcpy(p,vertices,sizeof p);
            const Row* m=palette.position.data()+(info.highestBone?std::to_integer<unsigned>(vertices[offsetof(Vertex,boneRows)]):0);
            for(unsigned i=0;i<3;++i)at[i]=m[i][0]*p[0]+m[i][1]*p[1]+m[i][2]*p[2]+m[i][3];
            const unsigned beyond=sides.beyond(at);
            together&=beyond;shown+=!sides.hide(beyond);
        }
        add(&Counts::vertices,info.vertices);
        add(&Counts::wrong,shown?shown:!sides.hide(together));
    }
};
inline Trial trial; // Game thread only.
#endif
}
