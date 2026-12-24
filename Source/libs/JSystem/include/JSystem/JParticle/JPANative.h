#ifndef JPANATIVE_H
#define JPANATIVE_H
// Native PICA particles (DUSK_PICA_GAME_DRAW builds): the JPA particle batch
// (JPAResource.cpp) drawn by the native engine, with no GX call. Every
// resource of every group (world and 2D) is drawn here; what cannot be drawn
// is refused and counted, never sent to GX.
//
// A resource runs inside a capture window: the JPA functions that would set GX state (the
// shape's pixel operations in setGX, the stage layout of setPTev/setCTev, the
// emitter's colour registers, texture loads and texture-coordinate
// generation) record it here instead. The batch's vertices (view space, the
// particle colour, texture coordinates computed on the CPU) go to a vertex
// sink; each closed primitive becomes one flat draw (game::drawFlat) with a
// native combiner program for the shape's colour and alpha formula. In a 2D
// group (not a world pass) the primitive goes through the J2D port instead
// (j2dnative::draw with the shape's look).
//
// The JPA combiner formulas, with the particle colour (TEV register 0, or the
// vertex colour) as the PICA primary colour and the environment colour
// (register 1) as a per-draw parameter:
//   colour 0: texture                0 alpha: primary * texture
//   colour 1: primary * texture      1 alpha: primary
//   colour 2: lerp(primary, 1, texture)
//   colour 3: lerp(env, primary, texture)
//   colour 4: texture * primary + env
//   colour 5: primary
// A secondary (mask) texture multiplies the result (setPTev's stage 1).
#include "dolphin/types.h"
#include <gx.h>
#include <mtx.h>

class JUTTexture;
class JPABaseEmitter;
class JPABaseShape;

namespace jpanative {
// Startup switch (native-particles-off.txt) and whether the engine is up.
void setEnabled(bool on);
bool enabled();
// Diagnostics (native-particle-skip.txt): resources left out by id (not
// drawn at all), for pixel A/B of a single resource.
void setLeftOnGx(u16 id);
bool leftOnGx(u16 id);

// The particle group being drawn: world groups (the main 3D pass, the
// published camera) draw in the camera's view space; the others (2D and
// menu groups) through the J2D port the game set. Set by the game around
// JPAEmitterManager::draw.
void setWorldPass(bool world);
bool worldPass();
// Fog of the group (GXSetFog PERSP_LIN with range adjustment, as the game's
// environment code sets it for its fog groups). Cleared by setWorldPass.
struct Fog {
    bool enabled;
    f32 start, end;
    GXColor color;
    bool radial;
    u16 center;
    u16 radius[10];
};
void setGroupFog(const Fog& fog);

// The capture window of one resource (or one emitter run).
void beginCapture(u16 resourceId);
void endCapture();
bool capturing();

// State the JPA functions record while capturing.
void setShape(const JPABaseShape& shape);       // setGX
void setStages(bool child, bool secondTexture);  // setPTev / setCTev
void setPrm(GXColor prm);                        // TEV register 0
void setEnv(GXColor env);                        // TEV register 1
bool takesEnv();                                 // the open primitive goes on under another setEnv
void setMap(u8 map, const JUTTexture* texture);  // GX_TEXMAP0..3
// Texture-coordinate generation of the emitter: identity, or the emitter's
// own matrix (null: identity; per-particle matrices and projections are
// computed by the batch itself).
void setEmitterTexMatrix(const f32 (*matrix)[4]);
const f32 (*emitterTexMatrix())[4];
// A particle whose own alpha is no higher than this draws nothing (-1: every
// particle draws): the image and the mask can only lower it, and the shape's
// alpha test and blend leave the picture as it was up to here.
int faintAlpha();
// Point size and line width (GXSetPointSize/GXSetLineWidth, sixths of a pixel).
void setPointSize(u8 sixths);
void setLineWidth(u8 sixths);
u8 pointSize();
u8 lineWidth();

// TEV register 0 as the capture holds it.
GXColor prm();
// Draws what the open primitive holds so far and keeps it open (a callback
// draws between two particles).
void flush();

// A corner as the open primitive keeps it: its place in view space and its
// colour; the texture coordinates of the main image and the particle's own
// (the mask's) apart. The draw writes the GPU's 60-byte vertex from them once.
struct Point {
    Vec position;
    GXColor color;
};
struct Coord {
    f32 s, t, rawS, rawT;
};
// Leaves, bones and feathers lit by the scene (d_particle.cpp, the light8 callbacks). Every blade of grass
// that is cut makes an emitter of its own with some ten leaves, and the original draws each of them alone
// and twice: its depth where it is solid, then its image. Here they are held for as long as nothing else is
// drawn and go out together, every depth first, then the images in the order they came. The picture is the
// same: only a solid texel writes its depth, and its image hides all that was drawn under it before.
// at: the middle, then the corners (right above, right below, left below, left above) in view space with
// their light. The capture's image, colours and pixel operations are the leaf's.
enum class Leaf : u8 {
    grass,   // the image times the light of its corners; until it fades its solid texels have a depth
    colored, // from the environment colour to its own by the image, lit from the middle to the corners
};
void holdLeaf(const Point (&at)[5], Leaf kind);
// Before an emitter is drawn: the leaves held so far go first, unless it only holds more of them
// (JPAParticleCallBack::holdsDraws).
void beforeEmitter(const JPABaseEmitter& emitter);

// The batch's geometry. A primitive is open between open() and close();
// close() draws it. quad: the four corners' coordinates when every quad of
// the primitive has the same ones (nothing is kept per corner then). In a
// world pass its environment colour may change between particles (setEnv):
// the primitive is one record in parts then, one GPU draw for each colour.
void open(bool triangles, const Coord* quad = nullptr);
void vertex(const Vec& position, GXColor color, bool vertexColor, f32 s, f32 t, f32 rawS, f32 rawT,
            const f32 (*projection)[4] = nullptr);
void particleDone();
// Corners written in place, between particles: room() is where the next one
// keeps its corners (24 always fit; coordRoom() their coordinates, unless
// open() was given the quad's), and particle(count) takes that many. What is
// written and not taken is not drawn. Not for projected coordinates: vertex()
// isolates a quad that needs clipping.
Point* room();
Coord* coordRoom();
void particle(unsigned count);
void close();

// Where the picture's particles cover it a dozen times over (the light
// spirits' splashes), every other new particle is not drawn and the one before
// it shows its image twice in one draw, the second time turned over. Each
// layer is read from and written back to the picture in video memory; the
// GameCube kept its picture in memory inside the GPU, where a layer cost
// little. A second read of a small image is cheap here too.
// A particle's way is settled at its first picture and stays (mTwin), so that
// none comes, goes or changes because of another. Only the drawing knows:
// every particle is made, moves and ends as before.
enum class Twin : u8 { unsettled, itself, twice, left };
// Whether the shape can be drawn so: its image's alpha times the particle's,
// blended over the picture or added to it, no mask, no matrix. And an image:
// not of four bits a texel, which only the first texture unit may read from
// video memory.
bool takesTwins();
bool twinImage(const JUTTexture& texture);
// The way of the particles that follow.
void setTwin(Twin twin);
// Whether an emitter's new particles are thinned (jpa_native::thins). own: the
// screens (whole pictures of pixels) all it has or will have cover at their
// fullest; burst: they are born together, as the picture's other bursts.
bool thins(f32 own, bool burst);
// Counts what the quads that follow cover, for the next picture's thins.
void countCover();
// The share of the picture of a rectangle that faces the eye (view space).
f32 screenShare(const Vec& centre, f32 halfWidth, f32 halfHeight);
// How the batch writes its quads. Every build puts them in place, with what
// the cull test worked out; diagnostics can go back to one corner after the
// other with everything worked out again (A/B "particlequads", the control),
// or do both and compare ("particleverify", dev_console.cpp).
enum class Quads : u8 { placed, corners, checked };
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
extern Quads quads;
struct QuadCheck {
    unsigned checked, different;
};
extern QuadCheck quadCheck;
void setQuads(unsigned way);
void takeQuadCheck(unsigned& checked, unsigned& different);
// Particles below faintAlpha() are drawn all the same (A/B "faintparticles",
// the control).
extern bool drawFaint;
// Intensity images keep two equal bytes a texel, as a pane's do (A/B
// "widetexels", the control).
extern bool wideTexels;
// Clear pixels reach the blend unit (A/B "clearpixels", the control).
extern bool blendClear;
// Images are read whole however small they are drawn (A/B "wholeimages", the
// control).
extern bool wholeImages;
// Quads keep the borders where their image cannot show (A/B "wholequads", the
// control).
extern bool wholeQuads;
// A primitive has one environment colour, and emitters with other colours of
// their own are drawn apart (false; A/B "particleparts", the control).
extern bool colorParts;
// Projected coordinates are divided at the corners alone, whatever way the
// shape faces (A/B "cornerdivide", the control).
extern bool cornerDivide;
// How twins are drawn: 1 as in every build; 0 each as itself, none left out
// (A/B "particletwins", the control); 2 as 0, but each reads its image a
// second time to no effect (A/B "twinread": what that read costs).
// particle-twins.txt sets it for a whole run.
extern unsigned twins;
// Since the start (DLTWINS): quads that read their image twice, particles left
// out; and in one picture of 32, the screens the counted quads cover with none
// left out and as sent.
struct TwinCount {
    unsigned quads, left, pictures;
    f32 whole, sent;
};
extern TwinCount twinCount;
#else
constexpr Quads quads = Quads::placed;
constexpr bool drawFaint = false;
constexpr bool wideTexels = false;
constexpr bool blendClear = false;
constexpr bool wholeImages = false;
constexpr bool wholeQuads = false;
constexpr bool colorParts = true;
constexpr bool cornerDivide = false;
constexpr unsigned twins = 1;
#endif

// Diagnostics.
struct Statistics {
    u32 draws, particles, vertices, refusedCompile, refusedImage, refusedDraw, noCamera, refusedResources,
        refusedBatch;
    u32 clipPrimitives, clipFaces, clipDrawn, clipOutside, clipFailed;
};
const Statistics& statistics();
// A resource not drawn (see JPAResource.cpp, native_pica_takes).
void countRefusedResource(u16 resourceId, int refractionKind);
// A base or child list the batch refused, so nothing of it was drawn. The
// first refusal of each resource is logged with its shape type, whether the
// shape is one the batch knows, the colour formula, the particles alive and
// the list's functions (one letter each, see native_refused_batch).
void countRefusedBatch(u16 resourceId, bool child, unsigned shape, bool shapeKnown, unsigned formula,
                       unsigned alive, const char* functions, unsigned callback);
}  // namespace jpanative

#endif
