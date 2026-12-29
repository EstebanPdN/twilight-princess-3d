#pragma once
#include "contracts.hpp"
namespace dusk::pica {
// Game-authored continuous canvas/window data, not a hardware register bank.
// Projection input already has right-handed clip depth [-W,0]. The framebuffer
// is the standard sideways display target: physical width=logical height.
struct CameraRegion {
    float canvasWidth{},canvasHeight{};
    float x{},y{},width{},height{};
    float nearDepth=0,farDepth=1;
};
struct CameraProjection {
    Matrix rows{};
    unsigned left{},top{},right{},bottom{}; // Physical PICA scissor bounds.
    bool mirrored{};
    void reflectX(unsigned physicalHeight) {
        // The LCD is sideways: logical X is physical Y. Reflect the entire
        // canvas, including the viewport offset and its scissor.
        for (float& v : rows[1]) v = -v;
        const unsigned oldTop = top;
        top = physicalHeight - bottom;
        bottom = physicalHeight - oldTop;
        mirrored = !mirrored;
    }
};
// One per-pass matrix/region preparation. No vertices, source command decoding,
// SDK calls, allocation, projection reconstruction or division by vertex W.
// Scissor edges round outward; exact physical raster/edge precision is unproved.
bool prepareCamera(const Matrix& projection,const CameraRegion&,unsigned physicalWidth,unsigned physicalHeight,CameraProjection&);
// No pixel of the canvas lies in the region (prepareCamera refuses such a one).
inline bool outsideCanvas(const CameraRegion& r){
    return r.width<=0||r.height<=0||r.x>=r.canvasWidth||r.y>=r.canvasHeight||r.x+r.width<=0||r.y+r.height<=0;
}
}
