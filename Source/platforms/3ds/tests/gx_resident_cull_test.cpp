#include "gx_resident_cull.hpp"
#include "ordon_render.hpp"
#include "gx_fog_visibility.hpp"
#include "gx_spring_visibility.hpp"
#include "gx_ordered_strip.hpp"

#include <algorithm>
#include <cassert>
#include <limits>
#include <random>
#include <vector>

namespace rc = dusk::native::gx::resident_cull;

static rc::Box box(float low, float high, float z = -.5f) {
    rc::Bounds bounds;
    const float a[]{low, 0.f, z}, b[]{high, 0.f, z};
    assert(bounds.add(a) && bounds.add(b));
    return bounds.box();
}

static std::array<rc::Uniform, 94> projection() {
    std::array<rc::Uniform, 94> uniforms{};
    uniforms[0][0] = uniforms[1][1] = uniforms[2][2] = 1.f;
    uniforms[31][0] = uniforms[32][1] = uniforms[33][2] = 1.f;
    uniforms[6][0] = uniforms[7][1] = uniforms[8][2] = uniforms[9][3] = 1.f;
    return uniforms;
}

static void checkClipping() {
    auto uniforms = projection();
    rc::Planes planes;
    assert(rc::makePlanes(uniforms, 0, rc::allPlanes, planes));
    assert(rc::classify(planes, box(2.f, 6.f), rc::allPlanes).outside == 1);
    assert(rc::classify<true>(planes, box(-2.f, 2.f), rc::allPlanes).crossing == 3);
    assert(rc::classify(planes, box(1.f, 1.f), rc::allPlanes).outside == 0);
    assert(rc::classify(planes, box(0.f, 0.f, .01f), rc::allPlanes).outside == 16);
    assert(rc::classify(planes, box(0.f, 0.f, .01f), rc::sidePlanes).outside == 0);
    assert(rc::classify(planes, box(0.f, 0.f, -2.f), rc::allPlanes).outside == 0);

    // Projection subtracts nearly equal eye-space terms. A margin built
    // from the already combined object-space row would miss that error.
    uniforms[0] = {0, 0, 0, 100001.f};
    uniforms[1] = {0, 0, 0, 100000.f};
    uniforms[6] = {1, -1, 0, .25f};
    uniforms[7] = {};
    assert(rc::makePlanes(uniforms, 0, rc::allPlanes, planes));
    assert(rc::classify(planes, box(0.f, 0.f), rc::allPlanes).outside == 0);
    uniforms[0][3] = std::numeric_limits<float>::infinity();
    assert(!rc::makePlanes(uniforms, 0, rc::allPlanes, planes));
    assert(!rc::makePlanes(uniforms, 92, rc::allPlanes, planes));
    rc::Bounds bounds;
    const float invalid[]{std::numeric_limits<float>::quiet_NaN(), 0.f, 0.f};
    assert(!bounds.add(invalid));
}

static void checkCoarsePlanes() {
    std::mt19937 generator(0x3d5);
    std::uniform_real_distribution<float> value(-10000.f, 10000.f);
    for (unsigned sample = 0; sample < 50000; ++sample) {
        float plane[]{value(generator), value(generator), value(generator), value(generator)};
        rc::Box bounds{};
        for (unsigned i = 0; i < 3; ++i) {
            bounds.center[i] = value(generator);
            bounds.extent[i] = std::fabs(value(generator)) * .25f;
        }
        // Compare to the full plane test, including near-boundary inputs.
        const auto& c = bounds.center;
        const auto& e = bounds.extent;
        const float dot = plane[0]*c[0] + plane[1]*c[1] + plane[2]*c[2];
        const float reach = std::fabs(plane[0])*e[0] + std::fabs(plane[1])*e[1] + std::fabs(plane[2])*e[2];
        if (sample % 2) plane[3] = reach - dot + value(generator);
        const float scale = std::fabs(plane[0]*c[0]) + std::fabs(plane[1]*c[1]) +
                            std::fabs(plane[2]*c[2]) + std::fabs(plane[3]) + reach;
        assert(rc::coarseOutside(plane, bounds) == (dot + plane[3] - reach > scale / 1024.f));
    }
}

static void checkPalette() {
    auto uniforms = projection();
    // Vertices from two bones can form one triangle across the screen.
    uniforms[31][3] = -4.f;
    const rc::MatrixBox boxes[]{{box(2.f, 2.f), 0}, {box(2.f, 2.f), 31}};
    assert(!rc::outsidePalette(uniforms, boxes, rc::allPlanes));
    uniforms[31][3] = 4.f;
    assert(rc::outsidePalette(uniforms, boxes, rc::allPlanes));
    uniforms[31][3] = -1.f;
    assert(!rc::outsidePalette(uniforms, boxes, rc::allPlanes));

    const std::uint16_t indices[]{0, 0, 0, 0, 0, 1, 1, 1, 1};
    const auto vertex = [](std::uint16_t index, float (&position)[3]) {
        position[0] = 2.f;
        position[1] = 0.f;
        position[2] = -.5f;
        return index ? 31u : 0u;
    };
    rc::PaletteRun runs[3];
    assert(rc::buildPaletteRuns(indices, vertex, runs) == 3);
    assert(runs[0].bound.row == 0 && runs[0].end == 3);
    assert(runs[1].bound.row == rc::mixedRows && runs[1].end == 6);
    assert(runs[2].bound.row == 31 && runs[2].end == 9);
    assert(rc::buildPaletteRuns(indices, vertex, std::span(runs).first(2)) == 0);

    rc::PaletteClipInputs input;
    input.save(runs,uniforms);
    assert(input.count==10&&input.matches(uniforms));
    auto changed=uniforms;
    changed[19][2]=3.f;
    assert(input.matches(changed));
    changed[33][1]=1.f;
    assert(!input.matches(changed));
    changed=uniforms;
    changed[6][0]=2.f;
    assert(!input.matches(changed));
    input.save(runs,changed);
    assert(input.matches(changed)&&!input.matches(uniforms));

    rc::DrawPlaneCache<94, 2> cache;
    for (const auto row : {0u, 31u, rc::mixedRows, 0u, 31u, 0u}) {
        const auto* cached = cache.find(uniforms, row, rc::allPlanes);
        if (row == rc::mixedRows) {
            assert(cached == nullptr);
            continue;
        }
        rc::Planes live;
        assert(cached && rc::makePlanes(uniforms, row, rc::allPlanes, live));
        for (unsigned q = 0; q < live.size(); ++q) {
            assert((*cached)[q].coeff == live[q].coeff);
            assert((*cached)[q].magnitude == live[q].magnitude);
        }
    }
    assert(cache.count == 2 && cache.reused == 3);
    rc::DrawPlaneCache<94, 1> invalid;
    assert(invalid.find(uniforms, 92, rc::allPlanes) == nullptr);
    assert(invalid.find(uniforms, 0, rc::allPlanes));
    assert(invalid.find(uniforms, 31, rc::allPlanes) == nullptr);
}

static void checkRuns() {
    const auto uniforms = projection();
    rc::Planes planes;
    assert(rc::makePlanes(uniforms, 0, rc::allPlanes, planes));
    const auto inside = box(0.f, 0.f), outside = box(3.f, 3.f), crossing = box(0.f, 3.f);
    constexpr unsigned count = rc::coarseIndices + 6;
    const rc::Box coarse[]{crossing, crossing};
    rc::MatrixBox fine[]{{outside, 0}, {inside, 0}, {outside, 0}, {outside, 0}, {inside, 0}};
    rc::Runs runs;
    assert(rc::refine(planes, rc::allPlanes, crossing, coarse, fine, count, runs));
    // The two removed interior sub-blocks are retained to avoid another draw.
    assert(runs.size == 1 && runs.ranges[0].first == 48 && runs.ranges[0].count == 150);
    assert(runs.indices == 150);

    // A larger gap would cost a draw while saving fewer than 192 indices.
    const rc::Box largeCoarse[]{crossing, crossing, crossing};
    rc::MatrixBox largeFine[12];
    for (auto& part : largeFine) part = {inside, 0};
    for (unsigned i = 2; i < 5; ++i) largeFine[i] = {outside, 0};
    runs.size = runs.indices = 0;
    assert(rc::refine(planes, rc::allPlanes, crossing, largeCoarse, largeFine, 576, runs));
    assert(runs.size == 1 && runs.indices == 576);

    // A sufficiently large gap is removed without changing draw order.
    largeFine[5] = {outside, 0};
    runs.size = runs.indices = 0;
    assert(rc::refine(planes, rc::allPlanes, crossing, largeCoarse, largeFine, 576, runs));
    assert(runs.size == 2 && runs.indices == 384);
    assert(runs.ranges[0].first == 0 && runs.ranges[0].count == 96);
    assert(runs.ranges[1].first == 288 && runs.ranges[1].count == 288);

    runs.size = runs.indices = 0;
    assert(rc::refine(planes, rc::allPlanes, inside, largeCoarse, largeFine, 576, runs));
    assert(runs.size == 1 && runs.indices == 576);
    runs.size = runs.indices = 0;
    assert(rc::refine(planes, rc::allPlanes, outside, largeCoarse, largeFine, 576, runs));
    assert(runs.size == 0 && runs.indices == 0);

    constexpr unsigned many = 2 * rc::maxRuns + 1;
    std::vector<rc::Box> manyCoarse(many, outside);
    const std::vector<rc::MatrixBox> manyFine(many * 4, {outside, 0});
    for (unsigned i = 0; i < many; i += 2) manyCoarse[i] = inside;
    runs.size = runs.indices = 0;
    assert(!rc::refine(planes, rc::allPlanes, crossing, manyCoarse, manyFine, many * rc::coarseIndices, runs));
}

static void checkOrderedBoundsAndRuns() {
    constexpr unsigned count = 16 * rc::coarseIndices + 3;
    static_assert(rc::orderedBoxCapacity * sizeof(rc::Bounds) == 576 * 1024);
    static_assert(rc::orderedBoxCount(768) == 32);
    static_assert(rc::orderedBoxCount(771) == 33);
    std::vector<std::uint16_t> indices(count);
    std::vector<std::array<float, 3>> points(count);
    for (unsigned i = 0; i < count; ++i) {
        indices[i] = count - 1 - i;
        // Every other coarse block is off screen. Inside a kept coarse
        // block, the first detail block still reaches the frustum edge.
        const float x = i / rc::coarseIndices % 2 || i % rc::coarseIndices >= rc::orderedIndices ?
            3.f : i % 3 == 0 ? 1.f : .25f;
        points[indices[i]] = {x, float(i % 3) * .1f, -.5f};
    }
    const auto before = indices;
    const auto position = [&](std::uint16_t i, float (&point)[3]) {
        std::copy(points[i].begin(), points[i].end(), point);
    };
    std::vector<rc::Bounds> detail(rc::orderedBoxCount(count));
    rc::Box whole;
    assert(rc::buildOrderedBounds(indices, position, detail, whole));
    assert(indices == before);
    std::vector<rc::Box> coarse;
    for (unsigned i = 0; i < detail.size(); i += rc::coarseIndices / rc::orderedIndices) {
        rc::Bounds bounds;
        for (unsigned j = i; j < std::min<unsigned>(i + rc::coarseIndices / rc::orderedIndices, detail.size()); ++j)
            bounds.include(detail[j]);
        coarse.push_back(bounds.box());
    }
    for (unsigned i = 0; i < count; ++i)
        for (unsigned a = 0; a < 3; ++a) {
            const auto& bound = detail[i / rc::orderedIndices];
            assert(points[indices[i]][a] >= bound.low[a] && points[indices[i]][a] <= bound.high[a]);
        }
    auto uniforms = projection();
    rc::Planes planes;
    assert(rc::makePlanes(uniforms, 0, rc::allPlanes, planes));
    rc::Runs runs, exact;
    assert(rc::orderedRuns(planes, rc::allPlanes, whole, coarse, detail, count, runs, &exact));
    std::vector<std::uint16_t> packed, expected;
    for (unsigned i = 0; i < exact.size; ++i) {
        const auto [first, size] = exact.ranges[i];
        packed.insert(packed.end(), indices.begin() + first, indices.begin() + first + size);
    }
    for (unsigned i = 0; i < count; ++i)
        if (i / rc::coarseIndices % 2 == 0 && i % rc::coarseIndices < rc::orderedIndices)
            expected.push_back(indices[i]);
    assert(exact.indices == expected.size() && packed == expected);
    assert(runs.size == rc::maxOrderedRuns && runs.indices < count);
    for (unsigned i = 0; i < count; i += 3) {
        const auto submitted = [&](unsigned triangle) {
            return std::any_of(runs.ranges, runs.ranges + runs.size, [triangle](const rc::Run& run) {
                assert(run.first % 3 == 0 && run.count % 3 == 0);
                return run.first <= triangle && triangle + 3 <= run.first + run.count;
            });
        };
        if (i / rc::coarseIndices % 2 == 0 && i % rc::coarseIndices < rc::orderedIndices)
            assert(submitted(i));
    }
    for (unsigned i = 1; i < runs.size; ++i)
        assert(runs.ranges[i-1].first + runs.ranges[i-1].count < runs.ranges[i].first);

    const unsigned many = (rc::maxRuns + 1) * rc::coarseIndices;
    std::vector<rc::Bounds> manyDetail(rc::orderedBoxCount(many));
    std::vector<rc::Box> manyCoarse(many / rc::coarseIndices);
    rc::Bounds manyWhole;
    for (unsigned i = 0; i < manyCoarse.size(); ++i) {
        rc::Bounds block;
        for (unsigned j = 0; j < rc::coarseIndices / rc::orderedIndices; ++j) {
            auto& box = manyDetail[i * (rc::coarseIndices / rc::orderedIndices) + j];
            const float point[3]{j ? 2.f : 0.f, 0.f, -.5f};
            assert(box.add(point));
            block.include(box);
        }
        manyCoarse[i] = block.box();
        manyWhole.include(block);
    }
    exact = {};
    rc::Runs limited;
    assert(rc::orderedRuns(planes, rc::allPlanes, manyWhole.box(), manyCoarse, manyDetail, many, limited, &exact));
    assert(limited.size == rc::maxOrderedRuns && exact.size == 0 && exact.indices == 0);

    assert(!rc::buildOrderedBounds(indices, position, std::span(detail).first(detail.size()-1), whole));
    points[indices.back()][0] = std::numeric_limits<float>::infinity();
    assert(!rc::buildOrderedBounds(indices, position, detail, whole));
    std::vector<std::uint16_t> oversized((rc::orderedBoxCapacity + 1) * rc::orderedIndices);
    std::vector<rc::Bounds> oversizedDetail(rc::orderedBoxCapacity + 1);
    assert(!rc::buildOrderedBounds(oversized, position, oversizedDetail, whole));
}

static void checkSpringEnvelope() {
    namespace spring = dusk::native::gx::spring_visibility;
    auto u = projection();
    u[9] = {0,0,-1,0};
    u[8] = {0,0,0,-1};
    const spring::Point extent{2000,1200,1000};
    spring::View initial, moved;
    assert(spring::view(u,0,extent,initial));
    spring::Envelope e;
    e.reset(initial);
    u[0][3] = 20;
    assert(spring::view(u,0,extent,moved) && e.contains(moved,extent));
    u[0][3] = 80;
    assert(spring::view(u,0,extent,moved) && !e.contains(moved,extent));
    u[0][3] = 0;
    u[0][0] = 2;
    assert(spring::view(u,0,extent,moved) && !e.contains(moved,extent));
    u[0][0] = std::numeric_limits<float>::quiet_NaN();
    assert(!spring::view(u,0,extent,moved));

    // Near a screen edge or an edge-on face, keep the triangle. Interior
    // counterclockwise faces can be rejected only on the one-sided cliff.
    auto a = spring::project(e,{-500,-500,-1000},true);
    auto b = spring::project(e,{500,-500,-1000},true);
    auto c = spring::project(e,{0,500,-1000},true);
    assert(spring::backFacing(a,b,c) && !spring::backFacing(c,b,a));
    auto edge = spring::project(e,{1001,0,-1000},true);
    assert(!edge.outside && !edge.interior && !spring::backFacing(a,b,edge));
    assert(spring::project(e,{1500,0,-1000},false).outside == 1);
    assert(!spring::project(e,{0,500,-1000},false).interior);
    assert(!spring::backFacing(a,b,spring::project(e,{0,-499,-1000},true)));
}

static void checkSpringDensity() {
    namespace spring = dusk::native::gx::spring_visibility;
    struct Vertex { spring::Point position; std::uint8_t attributes[20]{}; };
    static_assert(sizeof(Vertex)==32);
    auto u=projection();
    u[9]={0,0,-1,0};
    u[8]={0,0,0,-1};
    const spring::Point extent{2000,4500,1500};
    spring::View mono,stereo;
    spring::Envelope e;
    assert(spring::view(u,0,extent,mono));
    assert(spring::pairView(u,0,extent,0,200,stereo)&&mono.clip==stereo.clip&&mono.error==stereo.error);
    assert(!spring::pairView(u,0,extent,-.1f,200,stereo));
    assert(!spring::pairView(u,0,extent,.1f,std::numeric_limits<float>::infinity(),stereo));
    assert(!spring::pairView(u,92,extent,.1f,200,stereo));
    // The first four triangles project onto the screen. The fifth is
    // visible only in the shifted eye. The sixth is above both views.
    Vertex vertices[18]{};
    std::uint16_t source[18],selected[18]{};
    for(unsigned i=0;i<18;++i){
        source[i]=i;
        vertices[i].position={float(i*5),float(i%3==1?2:0)+(i<12?0.f:i<15?-1100.f:4000.f),-1000.f};
    }
    spring::Scratch scratch;
    auto keep=[&]{return spring::select(source,reinterpret_cast<const std::uint8_t*>(vertices),18,scratch,selected,e,false);};
    e.reset(mono);
    assert(keep()==12&&std::equal(source,source+12,selected));
    assert(spring::pairView(u,0,extent,.16f,200,stereo)&&!e.contains(stereo,extent));
    e.reset(stereo);
    assert(keep()==15&&std::equal(source,source+15,selected));
    for(unsigned i=12;i<15;++i)vertices[i].position[1]=1200.f+i;
    assert(spring::pairView(u,0,extent,.16f,3000,stereo));
    e.reset(stereo);
    assert(keep()==15&&std::equal(source,source+15,selected));
    // A rejected vertex must be outside the same clip half-space in
    // both projections, including near the eye, under camera moves and
    // on reuse after a change in the slider.
    std::mt19937 random(0x6badcafe);
    std::uniform_real_distribution<float> scalar(-1.f,1.f);
    unsigned rejected=0,reused=0;
    for(unsigned n=0;n<2000;++n){
        u[0][3]=scalar(random)*300;u[1][3]=scalar(random)*300;
        u[2][3]=scalar(random)*200;
        u[7]={scalar(random)*1.5f,scalar(random)*1.5f,scalar(random)*.3f,scalar(random)*10.f};
        const float t=std::fabs(scalar(random))*.2f,d=std::fabs(scalar(random))*3500;
        assert(spring::pairView(u,0,extent,t,d,stereo));
        e.reset(stereo);
        u[1][3]+=scalar(random)*15;
        const float changed=t*.9f;
        assert(spring::pairView(u,0,extent,changed,d,stereo));
        if(!e.contains(stereo,extent))continue;
        ++reused;
        for(unsigned trial=0;trial<100;++trial){
            const spring::Point v{scalar(random)*extent[0],scalar(random)*extent[1],scalar(random)*extent[2]};
            const auto out=spring::project(e,v,false).outside;
            if(!out)continue;
            ++rejected;
            const spring::Point position{v[0]+u[0][3],v[1]+u[1][3],v[2]+u[2][3]};
            const float x=position[0],w=-position[2],right=spring::dot(u[7],position);
            for(float y:{right,right+changed*(w-d)}){
                if(out&1)assert(x>w);
                if(out&2)assert(-x>w);
                if(out&4)assert(y>w);
                if(out&8)assert(-y>w);
            }
        }
    }
    assert(reused>1700&&rejected>10000);
}

static void checkOrderedStrips() {
    using dusk::native::gx::buildOrderedStrip;
    using Index=std::uint16_t;
    using Triangle=std::array<Index,3>;
    const auto normalize=[](Triangle t){return std::min({t,Triangle{t[1],t[2],t[0]},Triangle{t[2],t[0],t[1]}});};
    const auto expand=[&](std::span<const Index> strip){
        std::vector<Triangle> triangles;
        for(std::size_t i=2;i<strip.size();++i){
            Triangle t{strip[i-2],strip[i-1],strip[i]};
            if(i&1)std::swap(t[0],t[1]);
            if(t[0]!=t[1]&&t[1]!=t[2]&&t[2]!=t[0])triangles.push_back(normalize(t));
        }
        return triangles;
    };
    const Index originalStrip[]{0,1,2,3,4,5,5,9,9,10,11,12,13};
    auto expected=expand(originalStrip);
    std::vector<Index> originalTriangles;
    for(const auto& tri:expected)originalTriangles.insert(originalTriangles.end(),tri.begin(),tri.end());
    std::array<Index,64> out{};
    const auto n=buildOrderedStrip(originalTriangles,out);
    assert(n<originalTriangles.size()&&expand(std::span(out).first(n))==expected);
    assert(buildOrderedStrip(originalTriangles,std::span(out).first(n-1))==0);
    assert(buildOrderedStrip(std::span(originalTriangles).first(2),out)==0);
    const Index shortOdd[]{10,11,12, 13,14,15, 16,16,16, 16,17,18};
    const auto odd=buildOrderedStrip(shortOdd,out);
    const std::vector<Triangle> oddExpected{{10,11,12},{13,14,15},{16,17,18}};
    assert(expand(std::span(out).first(odd))==oddExpected);
}

static void checkStereoVisibility(){
    auto u=projection();
    u[9]={0,0,-1,0};
    rc::Planes mono,pair;
    assert(rc::makePlanes(u,0,rc::sidePlanes,mono));
    for(float t:{0.f,.015f,.05f,.2f})for(float d:{40.f,300.f,1200.f}){
        const rc::EyePadding padding{t*d,t};
        assert(rc::makePlanes(u,0,rc::sidePlanes,pair,padding));
        rc::DrawPlaneCache<94,4> cache;
        cache.padding=padding;
        const auto* cached=cache.find(u,0,rc::sidePlanes);
        assert(cached);
        for(float w:{5.f,40.f,300.f,1200.f,8000.f})for(int i=-240;i<=240;++i){
            const float y=w*i/200.f;
            const rc::Box b{{0,y,-w},{0,0,0}};
            const auto out=rc::classify(pair,b,rc::sidePlanes).outside;
            assert(rc::classify(*cached,b,rc::sidePlanes).outside==out);
            if(std::fabs(y)<=w||std::fabs(y+t*(w-d))<=w)assert(!out);
            if(!t)assert(out==rc::classify(mono,b,rc::sidePlanes).outside);
        }
    }
}
static void checkBothFogPasses(){
    namespace gx=dusk::native::gx;
    auto u=projection();
    assert(rc::projectionPadding(u[9],{.12f,400})==rc::EyePadding{});
    u[9]={0,0,-1,0};
    std::array<gx::CompactRigidVertexMT,12> vertices{};
    constexpr float y[]{-1050,0,2500,1050};
    for(unsigned n=0;n<12;++n)
        vertices[n].position={float(n%3),y[n/3]+float(n%2),-1000.f};
    std::array<std::uint16_t,rc::minFineIndices> ids{};
    for(unsigned n=0;n<ids.size();++n)
        ids[n]=3*(n/rc::fineIndices%4)+n%3;
    gx::FogVisibility fog;
    auto check=[&](float t,float d,unsigned mask){
        auto copy=ids;
        const auto count=fog.select(reinterpret_cast<const std::byte*>(vertices.data()),copy,u,
                                    rc::projectionPadding(u[9],{t,d}));
        unsigned at=0;
        for(auto i:ids)if(mask&(1u<<(i/3)))assert(at<count&&copy[at++]==i);
        assert(at==count);
    };
    check(0,200,2);           // only the centre group
    check(.12f,200,3);        // left eye brings the negative side in
    check(.12f,2000,11);      // conservative union includes the positive edge
    check(0,2000,2);          // hot topology, slider at zero
    fog.reset(1);
    check(.12f,2000,11);
}
static void checkOrdonSubmission(){
    using namespace dusk::native::ordon;
    static_assert(candidate(2049*3) && candidate(3814*3) && candidate(4129*3));
    static_assert(!candidate(398*3) && !candidate(2752*3) && !candidate(80*3));
    static_assert(!worthPacking(768,1,387,2) && worthPacking(768,1,384,2));
    static_assert(worthPacking(768,3,765,3) && !worthPacking(768,3,768,1));
    static_assert(!worthPacking(768,4,0,0) && !worthPacking(768,4,240,65));
    static_assert(skyOwner(731) && skyOwner(732) && skyOwner(801) && !skyOwner(733));
}
int main() {
    checkOrdonSubmission();
    checkBothFogPasses();
    checkStereoVisibility();
    checkSpringDensity();
    checkSpringEnvelope();
    checkClipping();
    checkCoarsePlanes();
    checkPalette();
    checkRuns();
    checkOrderedBoundsAndRuns();
    checkOrderedStrips();
}
