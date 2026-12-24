#pragma once

#include "gx_resident_cull.hpp"
#include "model_lod_store.hpp"
#include <cstring>

namespace dusk::native::gx::spring_visibility {

// Full resident batches of F_SP104/R01_00.arc:model.bmd (SHP1 1, 3, 7).
// First-use order and hashes use the existing model LOD batch rule.
struct BatchKey {
    unsigned vertices, indices, hash;
    std::array<float, 3> first;
};
inline constexpr BatchKey batches[]{
    {2606,7200,0x13585444,{70,-79,-112}}, {2775,7293,0x54d2b3b1,{8,-16,-30}},
    {2777,7470,0x2708c7ef,{118,55,89}}, {1847,4929,0x1fc6fff5,{-80,-6,51}},
    {3365,6426,0x496c42a1,{61,43,-78}}, {2733,5976,0xa62a4e91,{124,331,-65}},
    {1770,4173,0xa29974b6,{-2,-80,32}}, {826,3486,0xcd732ca3,{20,282,-53}}
};
inline int batchCandidate(const void* vertices, unsigned count) {
    if (!vertices) return -1;
    for (unsigned i = 0; i < std::size(batches); ++i) {
        const auto& b = batches[i];
        if (count == b.indices && !std::memcmp(vertices, b.first.data(), sizeof(b.first))) return int(i);
    }
    return -1;
}
inline bool matchesBatch(unsigned slot, std::span<const std::uint16_t> indices) {
    const auto& b = batches[slot];
    return indices.size() == b.indices && modelLodIndexHash(indices.data(), b.indices) == b.hash &&
           unsigned(*std::max_element(indices.begin(), indices.end())) + 1 == b.vertices;
}
inline int identify(const void* vertices, const std::uint16_t* indices, unsigned count) {
    const int slot = batchCandidate(vertices, count);
    return slot >= 0 && matchesBatch(unsigned(slot), {indices, count}) ? slot : -1;
}

using resident_cull::Uniform;
using Rows = std::array<Uniform,4>;
using Point = std::array<float,3>;
inline float dot(const Uniform& row, const Point& p) {
    return row[0]*p[0] + row[1]*p[1] + row[2]*p[2] + row[3];
}

struct View {
    Rows clip{};
    Uniform error{};
};

// Bound the two shader dot products using absolute terms before cancellation.
// An axis error covers every vertex in the list, including recentered meshes.
inline bool view(std::span<const Uniform> uniforms, unsigned row, const Point& extent, View& out) {
    if (uniforms.size() < 10 || row > uniforms.size()-3) return false;
    for (unsigned axis = 0; axis < 4; ++axis) {
        Uniform magnitude{};
        auto& c = out.clip[axis];
        const auto& proj = uniforms[6+axis];
        c = {0,0,0,proj[3]};
        magnitude[3] = std::fabs(proj[3]);
        for (unsigned k = 0; k < 3; ++k)
            for (unsigned j = 0; j < 4; ++j) {
                if (!(std::fabs(uniforms[row+k][j]) <= resident_cull::inputLimit &&
                      std::fabs(proj[k]) <= resident_cull::inputLimit &&
                      std::fabs(proj[3]) <= resident_cull::inputLimit)) return false;
                float term = proj[k]*uniforms[row+k][j];
                c[j] += term;
                magnitude[j] += std::fabs(term);
            }
        out.error[axis] = dot(magnitude, extent)/1024.f + 1.e-4f;
    }
    return true;
}

// Build an enclosure for both actual projection rows. The GPU rotates
// the screen, so stereo changes clip Y. Reusing the current position
// palette in both views avoids any assumption about how far the object
// is from the convergence plane. Include the second product's roundoff
// even when the two ideal projections almost coincide.
inline bool pairView(std::span<const Uniform> uniforms,unsigned row,const Point& extent,
                     float separation,float convergence,View& out){
    if(!view(uniforms,row,extent,out))return false;
    if(!std::isfinite(separation)||!std::isfinite(convergence)||separation<0||convergence<0)return false;
    if(!separation)return true;
    const auto& y=uniforms[7];
    const auto& w=uniforms[9];
    const stereo::Row divisor{w[0],w[1],w[2],w[3]};
    if(!stereo::perspective(divisor))return true;
    const auto left=stereo::leftRow({y[0],y[1],y[2],y[3]},divisor,separation,convergence);
    std::array<Uniform,10> other{};
    std::copy_n(uniforms.data()+row,3,other.begin());
    other[7]={left.x,left.y,left.z,left.w};
    View shifted;
    if(!view(other,0,extent,shifted))return false;
    Uniform change;
    for(unsigned i=0;i<4;++i)change[i]=std::fabs(shifted.clip[1][i]-out.clip[1][i]);
    const float reach=dot(change,extent)+shifted.error[1];
    if(!std::isfinite(reach))return false;
    out.error[1]=std::max(out.error[1],reach);
    return true;
}

struct Envelope {
    Rows reference;
    Uniform radius;
    bool contains(const View& now, const Point& extent) const {
        for (unsigned i = 0; i < 4; ++i) {
            Uniform change;
            for (unsigned j = 0; j < 4; ++j) change[j] = std::fabs(now.clip[i][j]-reference[i][j]);
            if (!(dot(change,extent) + now.error[i] <= radius[i])) return false;
        }
        return true;
    }
    void reset(const View& now) {
        reference = now.clip;
        for (unsigned i = 0; i < 4; ++i) {
            const auto& c = reference[i];
            // Allow camera motion by a few dozen world units before rebuilding.
            radius[i] = 2*now.error[i] + 32.f*(std::fabs(c[0])+std::fabs(c[1])+std::fabs(c[2]));
        }
    }
};

struct Vertex {
    unsigned outside;
    bool interior;
    float x, y, dx, dy;
};
inline Vertex project(const Envelope& e, const Point& p, bool facing) {
    const auto& r = e.radius;
    const float x = dot(e.reference[0],p), y = dot(e.reference[1],p), w = dot(e.reference[3],p);
    Vertex v{};
    v.outside = unsigned(x-w > r[0]+r[3]) | (unsigned(-x-w > r[0]+r[3]) << 1) |
                (unsigned(y-w > r[1]+r[3]) << 2) | (unsigned(-y-w > r[1]+r[3]) << 3);
    if (!facing || std::fabs(x)+r[0] >= w-r[3] || std::fabs(y)+r[1] >= w-r[3]) return v;
    const float z = dot(e.reference[2],p);
    if (z+r[2] >= 0 || z-r[2] <= -w+r[3]) return v;
    // A strictly interior triangle never gets new vertices from the clipper.
    // Enclose perspective division followed by the 1/16-pixel raster grid.
    v.interior = true;
    v.x = x/w; v.y = y/w;
    v.dx = (r[0]+std::fabs(v.x)*r[3])/(w-r[3]) + 1.f/(16*120) + 1.e-4f;
    v.dy = (r[1]+std::fabs(v.y)*r[3])/(w-r[3]) + 1.f/(16*200) + 1.e-4f;
    return v;
}
inline bool backFacing(const Vertex& a, const Vertex& b, const Vertex& c) {
    if (!a.interior || !b.interior || !c.interior) return false;
    const float x = b.x-a.x, y = b.y-a.y, u = c.x-a.x, v = c.y-a.y;
    const float dx = b.dx+a.dx, dy = b.dy+a.dy, du = c.dx+a.dx, dv = c.dy+a.dy;
    const float error = std::fabs(x)*dv + std::fabs(v)*dx + dx*dv +
                        std::fabs(y)*du + std::fabs(u)*dy + dy*du;
    return x*v-y*u > error + 1.e-6f; // PICA mode 1 keeps clockwise
}

inline constexpr unsigned maxVertices = [] {
    unsigned n = 0;
    for (const auto& batch : batches) n = std::max(n, batch.vertices);
    return n;
}();
// The last batch is the cliff, not a leaf or plant material.
inline constexpr unsigned foliageBatchCount = std::size(batches)-1;
// Only the cliff is single-sided. Leaves need four outcode bits per vertex.
inline constexpr unsigned cliffVertices = 826;
struct Scratch {
    std::array<std::uint8_t, maxVertices> outside;
    std::array<Vertex, cliffVertices> faces;
};

inline unsigned select(std::span<const std::uint16_t> source, const std::uint8_t* records,
                       unsigned nv, Scratch& scratch, std::uint16_t* output, const Envelope& e, bool facing) {
    facing = facing && nv == cliffVertices;
    for (unsigned i = 0; i < nv; ++i) {
        Point p;
        std::memcpy(p.data(), records+32*i, sizeof(p));
        const auto vertex = project(e,p,facing);
        scratch.outside[i] = std::uint8_t(vertex.outside);
        if (facing) scratch.faces[i] = vertex;
    }
    unsigned size = 0;
    for (unsigned i = 0; i < source.size(); i += 3) {
        const auto a = source[i], b = source[i+1], c = source[i+2];
        if (scratch.outside[a] & scratch.outside[b] & scratch.outside[c]) continue;
        if (facing && backFacing(scratch.faces[a],scratch.faces[b],scratch.faces[c])) continue;
        std::copy_n(source.data()+i, 3, output+size);
        size += 3;
    }
    return size;
}
}
