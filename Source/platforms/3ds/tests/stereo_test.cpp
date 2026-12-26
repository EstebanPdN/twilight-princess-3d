// Host test of the stereo 3D arithmetic (runtime/stereo_math.hpp): the left
// eye's projection rows (view-space and clip-space programs), the register
// words of the left eye (viewport, scissor), the settings file and the eased
// depth at the screen.
#include "../runtime/stereo_math.hpp"
#include "../runtime/screen_effects.hpp"

#include "../native/snapshot_layout.hpp"
#include <cmath>
#include <initializer_list>
#include <limits>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {
using namespace dusk::native::stereo;

int failures = 0;
void expect(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", what);
}
void near(double got, double want, double tolerance, const char* what) {
    if (std::fabs(got - want) <= tolerance) return;
    ++failures;
    std::printf("FAIL %s: got %.6f want %.6f\n", what, got, want);
}

// A GX perspective as gx_pica_math.cpp lays it out (row major, PICA y is
// GX's -x, w = -z_view): fovy 45 degrees, 400/240 aspect, near 10, far 50000.
struct Matrix {
    float m[16]{};
};
Matrix perspectiveMatrix() {
    const float n = 10.f, f = 50000.f, cot = 1.f / std::tan(22.5f * 3.14159265f / 180.f), aspect = 400.f / 240.f;
    Matrix p;
    p.m[0] = cot;               // PICA x: the 240 axis
    p.m[4 + 0] = -cot / aspect; // PICA y: the 400 axis, from -x
    p.m[8 + 2] = n / (f - n);   // z row (0, 0, a, b): the PICA's 0..-1 depth
    p.m[8 + 3] = f * n / (f - n);
    p.m[12 + 2] = -1.f;         // w row (0, 0, -1, 0)
    return p;
}
Row rowOf(const Matrix& p, int r) { return {p.m[4 * r], p.m[4 * r + 1], p.m[4 * r + 2], p.m[4 * r + 3]}; }
float apply(const Row& r, const float (&v)[4]) { return dot(r, v); }

void testWordsRoundTrip() {
    const Row r{1.5f, -2.25f, 3.f, 0.125f};
    std::uint32_t words[4];
    rowToWords(r, words);
    float w;
    std::memcpy(&w, &words[0], 4);
    expect(w == 0.125f, "the first uniform word is w (Citro3D's C3D_FVec order)");
    const Row back = rowFromWords(words);
    expect(back.x == r.x && back.y == r.y && back.z == r.z && back.w == r.w, "row words round trip");
}

void testPerspectiveDetection() {
    const Matrix p = perspectiveMatrix();
    expect(perspective(rowOf(p, 3)), "a GX perspective's w row divides by depth");
    expect(!perspective(Row{0, 0, 0, 1}), "an orthographic w row (0,0,0,1) does not");
    float a{}, b{};
    expect(clipPerspective(p.m, a, b), "the clip projection of a GX perspective is recognised");
    near(a, p.m[10], 0, "a is P[2][2]");
    near(b, p.m[11], 0, "b is P[2][3]");
    Matrix ortho;
    ortho.m[0] = ortho.m[5] = ortho.m[10] = ortho.m[15] = 1.f;
    expect(!clipPerspective(ortho.m, a, b), "an orthographic clip projection is not");
    Matrix skewed = p;
    skewed.m[8] = 0.5f; // z depends on x: not the GX layout
    expect(!clipPerspective(skewed.m, a, b), "a z row reading x is not the GX layout");
}

// The left eye of a view-space point: y_left/w = y/w + T*(1 - D/w).
void testLeftRow() {
    const Matrix p = perspectiveMatrix();
    const Row y = rowOf(p, 1), w = rowOf(p, 3);
    const float t = 0.08f, d = 300.f; // 16 px at infinity, the screen at depth 300
    const Row left = leftRow(y, w, t, d);
    const float depths[] = {20.f, 150.f, 300.f, 900.f, 40000.f};
    for (const float depth : depths) {
        const float v[4] = {37.f, -12.f, -depth, 1.f};
        const float clipW = apply(w, v), clipY = apply(y, v), leftY = apply(left, v);
        near(clipW, depth, 1e-3, "w is the view depth");
        near(leftY / clipW - clipY / clipW, t * (1.f - d / depth), 1e-5, "left-eye offset after the divide");
    }
    const float atScreen[4] = {5.f, 9.f, -d, 1.f};
    near(apply(left, atScreen), apply(y, atScreen), 1e-3, "a point at the screen depth is the same for both eyes");
    const float far[4] = {0.f, 0.f, -1e6f, 1.f};
    near(apply(left, far) / apply(w, far) - apply(y, far) / apply(w, far), t, 1e-3,
         "a point at infinity is the full separation apart (to the left: PICA y grows to the left)");
    const float near_[4] = {0.f, 0.f, -100.f, 1.f};
    expect(apply(left, near_) / apply(w, near_) < apply(y, near_) / apply(w, near_),
           "a point nearer than the screen moves the other way (out of the screen)");
}

// The CPU route: the colour program reads clip-space positions made by P and
// applies identity rows; the patched row must equal the view-space answer.
void testLeftClipRow() {
    const Matrix p = perspectiveMatrix();
    float a{}, b{};
    expect(clipPerspective(p.m, a, b), "perspective for the clip test");
    const float t = 0.064f, d = 420.f;
    const Row viewLeft = leftRow(rowOf(p, 1), rowOf(p, 3), t, d);
    const Row identityY{0, 1, 0, 0}, identityZ{0, 0, 1, 0}, identityW{0, 0, 0, 1};
    const Row clipLeft = leftClipRow(identityY, identityZ, identityW, t, d, a, b);
    const float points[][4] = {{10.f, 20.f, -30.f, 1.f}, {-400.f, 75.f, -420.f, 1.f}, {0.f, 0.f, -9000.f, 1.f}};
    for (const auto& v : points) {
        const float c[4] = {apply(rowOf(p, 0), v), apply(rowOf(p, 1), v), apply(rowOf(p, 2), v), apply(rowOf(p, 3), v)};
        near(apply(clipLeft, c), apply(viewLeft, v), std::fabs(apply(viewLeft, v)) * 1e-4 + 1e-3,
             "the clip-space row gives the view-space left eye");
    }
}

void testRegisters() {
    expect(leftViewport(0) == (400u << 16), "the left viewport is 400 rows up");
    expect(leftViewport((7u << 16) | 3u) == ((407u << 16) | 3u), "x stays");
    expect(viewportFits(0), "a viewport at row 0 fits");
    expect(viewportFits(111u << 16), "row 111 + 400 = 511 fits");
    expect(!viewportFits(112u << 16), "row 112 + 400 does not fit the signed field");
    expect(!viewportFits(0x3ffu << 16), "a negative row (-1) does not fit");
    std::uint32_t left[3];
    const std::uint32_t none[3] = {0, 0, 0};
    leftScissor(none, left);
    expect(left[0] == 3 && left[1] == (400u << 16) && left[2] == ((799u << 16) | 239u),
           "a draw without a scissor gets the left eye's half");
    const std::uint32_t own[3] = {3, (10u << 16) | 4u, (200u << 16) | 100u};
    leftScissor(own, left);
    expect(left[0] == 3 && left[1] == ((410u << 16) | 4u) && left[2] == ((600u << 16) | 100u),
           "a draw's own scissor moves 400 rows up");
}

void testSettings() {
    using dusk::pica::snapshot::Eyes;
    const Eyes pair{41,71,33};
    const std::uint32_t inputs[3]{41,98,41};
    std::uint32_t targets[3]{};
    expect(!pair.select(inputs,targets,34) && !Eyes{}.select(inputs,targets,0),"no stale texture from another frame");
    expect(pair.select(inputs,targets,33) && targets[0]==71 && targets[1]==0 && targets[2]==71,"only the scene texture switches eyes");
    // A water reads the frame copy in its own place on the screen, whatever the
    // copy's size: pixel 200 - 200 y/w of 400, in the left eye's picture too.
    namespace snapshot=dusk::pica::snapshot;
    for(bool classic:{false,true}){
        const float width=classic?320.f:400.f, left=classic?40.f:0.f;
        for(float canvas:{304.f,608.f})for(unsigned x=0;x<=304;++x)
            near(snapshot::sourceX(canvas*x/304,canvas,classic),left+width*x/304,0.0001,"copy skips borders");
        for(auto layout:{snapshot::layout(304,224),snapshot::smaller(snapshot::Size::half)}){
            layout.classic=classic;
            const float pixels=layout.x*304;
            near(snapshot::perNdc(layout)*512*10/pixelsPerNdc,-10*pixels/width,0.0001,"ten pixels in the other eye");
        }
    }
    const Row y{0,1.2f,0.1f,0},q{0,0,-1,0};
    const Row eye=leftRow(y,q,10/pixelsPerNdc,300);
    for(const snapshot::Layout copy:{snapshot::layout(304,224),snapshot::smaller(snapshot::Size::disc),snapshot::smaller(snapshot::Size::half)}){
        const float texels=copy.x*304/400; // Of a pixel.
        const Row place{0,-200*texels/512*y.y,200*texels/512*(q.z-y.z),0};
        const Row left=leftRow(place,q,10/pixelsPerNdc*snapshot::perNdc(copy),300);
        for(float depth:{100.f,300.f,900.f})for(float up:{-40.f,0.f,70.f}){
            const float point[4]{0,up,-depth,1};
            near(dot(left,point)/depth*512/texels,200-200*dot(eye,point)/depth,0.001,"water copy and left-eye silhouette stay registered");
        }
    }
    Settings s;
    expect(s.pixels == 10.f && s.screen == 0.6f, "defaults");
    parseSettings("pixels=20\nscreen=0.5\r\nslider=0.8\n", s);
    near(s.pixels, 20, 0, "pixels");
    near(s.screen, 0.5, 1e-6, "screen");
    parseSettings("slider=1\n", s);
    for (float slider : {0.f, 1.f, 0.f, 0.5f, 0.f}) {
        expect(wantsStereo(slider,s,true,true,false) == (slider > 0.f), "hardware slider wins over stale SD override");
    }
    expect(!wantsStereo(1.f,s,true,true,true) && !wantsStereo(1.f,s,false,true,false) &&
           !wantsStereo(1.f,s,true,false,false), "reduced, unlinked or unguarded pictures stay mono");
    Settings flat;
    parseSettings("pixels=0 slider=1", flat);
    expect(!wantsStereo(1.f,flat,true,true,false), "no duplicate draws at zero separation");
    Settings bad;
    parseSettings("pixels=99 screen=0 slider=2\njunk\nnothing= other=3\n", bad);
    expect(bad.pixels == 10.f && bad.screen == 0.6f, "out-of-range values are ignored");
    Settings comma;
    parseSettings("slider=0,pixels=8", comma);
    expect(wantsStereo(1.f,comma,true,true,false), "SD cannot force the slider down either");
    near(comma.pixels, 8, 0, "pixels by a comma list");
}

void testConvergence() {
    const Settings s;
    Convergence c;
    near(c.step(500.f, s), 300.f, 1e-4, "the first picture takes the wanted depth at once");
    near(c.step(1000.f, s), 300.f + (600.f - 300.f) * 0.25f, 1e-3, "then it eases a quarter of the way");
    Convergence none;
    near(none.step(0.f, s), 360.f, 1e-4, "no camera: the fallback distance");
    Convergence close;
    near(close.step(20.f, s), 80.f, 1e-4, "clamped to the nearest depth");
    Convergence far;
    near(far.step(90000.f, s), 1200.f, 1e-4, "clamped to the farthest depth");
}

void testCloseups() {
    CloseSubjects heads{};
    const float bad=std::numeric_limits<float>::quiet_NaN();
    heads.include(0,0,-5,2);
    heads.include(0,0,2,2);
    heads.include(0,0,5,0);
    heads.include(0,0,5,bad);
    heads.include(0,0,bad,2);
    heads.include(bad,0,5,2);
    heads.include(0,bad,5,2);
    heads.include(0,0,std::numeric_limits<float>::infinity(),2);
    heads.include(-10.1f,0,10,2);
    heads.include(10.1f,0,10,2);
    heads.include(0,-8.1f,10,2);
    heads.include(0,8.1f,10,2);
    expect(!heads.nearest,"outside, invalid, behind or letterboxed subjects ignored");
    heads.include(0,0,344,2);
    heads.include(-96,76.8f,96,2);
    heads.include(0,0,258,2);
    near(heads.nearest,96,0,"choose the closer face at the viewport edge");
    Convergence c{408};
    c.limitCloseup(0);
    c.limitCloseup(bad);
    near(c.value,408,0,"no observation leaves the camera alone");
    c.limitCloseup(heads.nearest);
    near(c.value,81.6f,1e-4,"the first frame after a prison camera cut");
    c.limitCloseup(844);
    near(c.value,81.6f,1e-4,"a far subject cannot pull the screen back");
    near(c.step(679,{}),81.6f+(407.4f-81.6f)*0.25f,1e-4,"ease away after the close-up");
    const Row y{0,1,0,0},w{0,0,-1,0};
    for(float distance : {40.f,77.f,96.f,121.f,255.f,413.f}){
        Convergence d{408};d.limitCloseup(distance);
        for(unsigned i=0;i<=100;++i){
            const float slider=i/100.f;
            auto left=leftRow(y,w,slider*10/pixelsPerNdc,d.value);
            const float dx=(left.w-distance*left.z)*pixelsPerNdc/distance;
            near(dx,slider*1.5f,1e-4,"subject disparity follows the slider in a close-up");
        }
    }
}
// Nothing may come out of the screen by more than `pop` pixels.
void testComfort(){
    // The depth buffer's words back to view depths.
    const float a=-0.0001f,b=-10.001f;
    for(float w : {12.f,80.f,600.f,9000.f})near(viewDepth(a-b/w,a,b),w,w*2e-3f,"view depth of a depth word");
    near(viewDepth(a,a,b),0,0,"the horizon is no depth");
    near(viewDepth(.5f,a,3.f),0,0,"no depth without a perspective");
    NearestDepths words;
    for(float word : {.1f,.9f,.2f,.8f,.7f,.05f})words.include(word);
    near(words.third,.7f,0,"two specks do not move the picture");
    // A level camera 100 above the water, one unit of picture height a unit of depth away.
    const float level[3][4]={{1,0,0,0},{0,1,0,-100},{0,0,1,0}};
    near(planeDepth(level,1.f,1.f,100,0),92,1e-3f,"water at the lower edge");
    near(planeDepth(level,1.f,2.f,100,0),184,1e-3f,"a narrower view sees it farther away");
    expect(planeDepth(level,1.f,1.f,100,0)==planeDepth(level,2.f,1.f,100,0),"a level camera sees an even horizon");
    near(planeDepth(level,1.f,1.f,5,0),5,1e-3f,"close to the surface, its true height");
    const float down[3][4]={{1,0,0,0},{0,0,1,0},{0,1,0,0}}; // forward is -y
    expect(planeDepth(down,1.f,1.f,100,300)==0,"a surface behind the camera is not seen");
    // Swimming: the water passes a step in front of the camera for all sliders.
    const Settings s;
    for(unsigned i=1;i<=20;++i){
        const float t=i/20.f*s.pixels/pixelsPerNdc,pop=s.pop/pixelsPerNdc/t;
        const auto out=[&](float d,float w){return t*(d/w-1)*pixelsPerNdc;};
        Convergence c;
        for(int n=0;n<60;++n)c.step(500,s);
        near(c.value,300,1e-2f,"open ground");
        float before=c.value;
        for(int n=0;n<90;++n){
            const float seen=80.f-60.f*std::fmin(1.f,n/30.f);
            const float d=c.step(500,s,seen,pop);
            expect(out(d,seen)<=1.5f*s.pop+1e-3f,"never far out of the screen, not even for a picture");
            expect(d<=before+1e-3f,"approaching water only pushes the picture in");
            before=d;
        }
        expect(out(c.value,20)<=s.pop+.05f,"at rest no more than pop");
        // Out of the water it comes back slowly.
        const float in=c.value;
        c.step(500,s,4000,pop);
        expect(c.value>in&&c.value<in+(300-in)*.11f,"slow return");
        for(int n=0;n<120;++n)c.step(500,s,4000,pop);
        near(c.value,300,.1f,"and whole");
        // The title: everything behind the screen.
        Convergence title;
        for(int n=0;n<60;++n)title.step(900,s,150,0);
        expect(out(title.value,150)<0,"the title's world is behind its logo");
    }
}
void testClassicTaps(){
    using namespace dusk::native;
    constexpr double step=6.283185307179586/65536.;
    for(unsigned size=0;size<256;++size){
        const float radius=float(size)/6400;
        constexpr float inverseScale=.8f;
        const auto taps=classicBloomTaps(radius,inverseScale,
            [](std::uint16_t a){return float(std::cos(a*step));},
            [](std::uint16_t a){return float(std::sin(a*step));});
        for(unsigned i=0;i<8;++i){
            const auto single=bloomUvOffset(taps[i],false);
            const auto both=bloomUvOffset(taps[i],true);
            const double angle=i?step*0x2492*(i-1):0;
            near(single[0],i?-std::sin(angle)*radius:0,2.e-7,"ring step y");
            near(single[1],i?-std::cos(angle)*radius*inverseScale:0,2.e-7,"ring step x");
            near(both[0],single[0],0,"vertical radius in the pair");
            near(both[1]*2,single[1],0,"horizontal radius per eye");
        }
        for(unsigned batch=0;batch<8;batch+=3){
            float offset[3]{};
            for(unsigned i=0;i<3&&batch+i<8;++i)offset[i]=bloomUvOffset(taps[batch+i],true)[1];
            for(unsigned height:{128u,256u})for(bool upper:{true,false}){
                const BloomHalf half(upper,height,offset);
                expect(half.count>=2&&half.count<=5,"tap strip size");
                for(unsigned i=0;i<half.count;++i)for(float delta:offset){
                    const float coord=half.sample(half.knots[i]+delta);
                    expect(upper?coord>=.5f+.5f/height:coord<=.5f-.5f/height,"eight-tap eye isolation");
                }
            }
        }
    }
}
}

int main() {
    testClassicTaps();
    // Check interpolation at every pixel, including coincident taps.
    for(unsigned rows : {128u,256u})for(int r=0;r<=16;++r){
        const float taps[3]={r/800.f,-r/1600.f,-r/1600.f};
        const unsigned height=rows==128?800:128;
        for(unsigned y=0;y<height;++y){
            const bool upper=y>=height/2;
            BloomHalf h(upper,rows,taps);
            const float t=(y+.5f)/height;
            unsigned j=1;
            while(j<h.count && t>h.knots[j])++j;
            expect(j<h.count,"bloom interval");
            if(j==h.count)continue;
            const float a=h.knots[j-1],b=h.knots[j];
            for(float tap:taps){
                const float lo=h.sample(a+tap),hi=h.sample(b+tap);
                const float actual=lo+(t-a)/(b-a)*(hi-lo);
                const float bound=.5f+(upper?.5f:-.5f)/rows;
                near(actual,upper?std::fmax(bound,t+tap):std::fmin(bound,t+tap),2e-7,"eye-local bloom");
            }
        }
    }
    CapturePrefix prefix;
    expect(prefix.finish(100)==100,"mono capture unchanged");
    prefix.beforeLeft(true,20,100);
    expect(prefix.finish(180)==100,"only right-eye commands are inspected");
    expect(!prefix.finish(99),"truncated capture");
    prefix.beforeLeft(true,20,220);
    expect(!prefix.finish(300),"interleaved runs cannot be cached");
    prefix={};prefix.beforeLeft(false,20,100);
    expect(!prefix.finish(180),"foreign command buffer");
    prefix={};prefix.beforeLeft(true,20,20);
    expect(!prefix.finish(180),"empty right-eye prefix");
    testWordsRoundTrip();
    testPerspectiveDetection();
    testLeftRow();
    testLeftClipRow();
    testRegisters();
    testSettings();
    testConvergence();
    testCloseups();
    testComfort();
    if (failures) {
        std::printf("%d failures\n", failures);
        return 1;
    }
    std::printf("stereo math: all checks passed\n");
    return 0;
}
