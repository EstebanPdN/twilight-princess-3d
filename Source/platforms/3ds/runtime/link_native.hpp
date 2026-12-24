#pragma once
// Link packets. The game thread takes material lists, matrix
// loads, vertex bindings and groups from J3D. It can compile the first
// packet directly instead of capturing the GX walk to learn its layout.
// Constant list values are stored in native order. Dynamic lists carry only
// values after their template is checked. The worker still maintains the
// shared register state inherited by later draws outside the player model.
//
// The first draw of a geometry group builds a resident record from its
// primitives. Compatible records can use prevalidated PICA command words.
// An unsupported packet still takes the captured walk. Verification of the
// note producer deliberately learns from an independent walk.
#include <cstdint>
#include <cstring>

namespace dusk::native::linknative {
// Initialize the packet from J3D on its first appearance. The regular
// material stream is still available for unsupported shapes and diagnostics.
inline bool compileFromModel{};
// Single render consumer, sampled after the worker drains.
inline unsigned modelSegments{},modelChanges{},shapesSeen{},picaDraws{},plannedDraws{},meshDraws{},sourceDraws{};
inline unsigned verified{},different{},lost{};
// The capture's operations (gx_stream.hpp PacketOp; packet_tape.cpp asserts
// that the numbers are the same).
enum Op:std::uint32_t {opBp=1,opCp=3,opXf=4,opList=5,opBind=7,opDiff=10,opShape=11};
// Why a packet did not go the direct way (the periodic report names them).
enum class Fallback:std::uint8_t {
    none,
    // The packet or one of its shapes, from J3D's data.
    packetData,   // no material list, no shape, a model of another owner in the chain, over 1024 shapes
    instances,    // an instance batch (J3DNativeInstances.h)
    farSheen,     // the far sheen level of detail (GX calls of its own)
    cpuArrays,    // CPU skinning, or vertex arrays the CPU rewrote (generation 0)
    shapeData,    // no vertex setup or vertex data, a group without list, a shape without matrix
    pipeline,     // a CPU pipeline, NBT, the model's LOD flag
    differedMatrix, // texture matrices loaded with every position matrix (J3DDifferedTexMtx)
    matrixType,   // a shape matrix type the direct writer does not cover (billboards, the plain types)
    skinMerge,    // the skin palette merges this shape's groups (J3DNativeSkinPalette.h)
    texture,      // a texture the direct notes do not cover (a palette, an empty or unavailable one)
    notesFull,    // the notes did not fit
    count
};
inline constexpr const char* fallbackNames[unsigned(Fallback::count)]{
    "none","packet","instances","sheen","cpu arrays","shape","pipeline","differed matrix","matrix type","skin merge","texture","notes full"};

// The notes of one packet, in the capture's format: `op | words << 8`, then
// the operation's own words (gx_stream.hpp). Written by the game thread only.
struct Notes {
    std::uint32_t* words{};std::uint32_t capacity{},used{},ops{},shapes{};
    bool full{};
    // An owned, versioned GD material list in these notes. Differential
    // lists, vertex setup and externally supplied lists use the old proof.
    std::uint32_t materialAt{}, materialRevision{};
    std::uint32_t* take(std::uint32_t op,std::uint32_t count){
        if(capacity-used<count){full=true;return nullptr;}
        std::uint32_t* const at=words+used;
        at[0]=op|(count<<8);used+=count;++ops;
        return at;
    }
    static void pointer(std::uint32_t* at,const void* value){
        const auto bits=std::uint64_t(reinterpret_cast<std::uintptr_t>(value));
        at[0]=std::uint32_t(bits);at[1]=std::uint32_t(bits>>32);
    }
    // CommandStream::writeBp, writeCp, writeXf, call and bindArray while a
    // tape's capture is open, each as the capture notes it.
    void bp(std::uint32_t reg,std::uint32_t value){if(auto* at=take(opBp,3)){at[1]=reg;at[2]=value;}}
    void cp(std::uint32_t reg,std::uint32_t value){if(auto* at=take(opCp,3)){at[1]=reg;at[2]=value;}}
    void xf(std::uint32_t address,const std::uint32_t* values,std::uint32_t count){
        if(auto* at=take(opXf,3+count)){at[1]=address;at[2]=count;std::memcpy(at+3,values,count*4);}
    }
    void list(const void* data,std::uint32_t size,bool differential){
        if(auto* at=take(differential?opDiff:opList,4)){pointer(at+1,data);at[3]=size;}
    }
    void bind(std::uint32_t slot,const void* data,std::uint32_t size,std::uint32_t stride,bool little){
        if(auto* at=take(opBind,5)){at[1]=slot|(stride<<8)|(std::uint32_t(little)<<16);pointer(at+2,data);at[4]=size;}
    }
    // tape::captureShape: the shape as it would be queued (gx_worker.hpp
    // QueuedShape, whole; its size is a multiple of four bytes).
    void shape(const void* queued,std::uint32_t bytes){
        if(auto* at=take(opShape,1+bytes/4)){std::memcpy(at+1,queued,bytes);++shapes;}
    }
};

enum class Mode:std::uint8_t {off,on,verify};
// What the end of a packet's direct notes came to.
enum class End:std::uint8_t {
    walk,        // a miss or a refusal: the caller puts J3D's state back and takes the captured walk
    shipped,     // the packet is done: its record is queued and both banks have it (or will, by the tape's rules)
    kept,        // verify mode: the notes are kept; the caller puts J3D's state back and takes the captured walk
    tapeVerify   // the tapes' own verify mode (packet-tape.txt v): the record ran on the scratch bank; the caller
                 // puts J3D's state back, runs the original code uncaptured and calls tape::verified()
};
}
