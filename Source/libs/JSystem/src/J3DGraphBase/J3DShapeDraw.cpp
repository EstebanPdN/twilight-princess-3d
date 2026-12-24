#include "JSystem/JSystem.h"  // IWYU pragma: keep

#include <cstring>
#include <gx.h>
#include <stdint.h>
#include "JSystem/J3DGraphBase/J3DShapeDraw.h"
#include "JSystem/JKernel/JKRHeap.h"

#if TARGET_PC
#if defined(DUSK_PICA_GAME_DRAW)
#include <optional>
#else
#include <aurora/dl.hpp>
#endif
#if !defined(DUSK_TARGET_3DS)
#include <tracy/Tracy.hpp>
#endif

namespace {
#if defined(DUSK_PICA_GAME_DRAW)
// Native build: the stride-only display-list reader of aurora (aurora/dl.hpp,
// lib/gx/dl.cpp Reader(dl, size, stride)), command for command, without the
// GX display-list library. Big-endian GX lists; a command it cannot size
// stops the walk (failed(), pos() at that command), as the original does.
namespace nativedl {
struct DrawCmd {
    u16 vtxCount;
    const u8* vertices;
};
struct Command {
    enum class Kind { Draw, DrawIndexed, Passthrough };
    Kind kind;
    const u8* data;
    u32 size;
    DrawCmd draw;
};
class Reader {
public:
    Reader(const u8* dl, u32 size, u8 stride) : mData(dl), mSize(size), mStride(stride) {
        mFailed = (dl == nullptr && size != 0) || stride == 0;
    }
    bool failed() const { return mFailed; }
    u32 pos() const { return mPos; }
    std::optional<Command> next() {
        if (mFailed || mPos >= mSize) return std::nullopt;
        const u32 start = mPos;
        const u8 cmd = mData[start];
        const u8 opcode = cmd & GX_OPCODE_MASK;
        const u32 left = mSize - start;
        switch (opcode) {
        case GX_NOP:
        case GX_CMD_INVL_VC: return passthrough(start, 1);
        case GX_LOAD_BP_REG & GX_OPCODE_MASK: return passthrough(start, 5);
        case GX_LOAD_CP_REG: return passthrough(start, 6);
        case GX_LOAD_XF_REG:
            if (left < 5) return fail();
            return passthrough(start, 5 + (be16at(start + 1) + 1) * 4);
        case GX_LOAD_INDX_A:
        case GX_LOAD_INDX_B:
        case GX_LOAD_INDX_C:
        case GX_LOAD_INDX_D: return passthrough(start, 5);
        case GX_CMD_CALL_DL: return passthrough(start, 9);
        case GX_AURORA: {
            if (left < 3) return fail();
            const u16 sub = be16at(start + 1);
            if (sub >= GX_AURORA_LOAD_ARRAYBASE && sub < GX_AURORA_LOAD_ARRAYBASE + 16)
                return passthrough(start, 16);
            if (sub != GX_AURORA_DRAW_INDEXED || left < 10 || !isDraw(mData[start + 3] & GX_OPCODE_MASK))
                return fail();
            const u16 vtxCount = be16at(start + 4);
            const u32 indexCount = (u32(be16at(start + 6)) << 16) | be16at(start + 8);
            const u32 remaining = left - 10;
            const u32 vertexBytes = u32(vtxCount) * mStride;
            if (vertexBytes > remaining || indexCount > (remaining - vertexBytes) / sizeof(u16)) return fail();
            const u32 idxBytes = indexCount * sizeof(u16);
            for (u32 i = 0; i < indexCount; ++i) {
                u16 index;
                std::memcpy(&index, mData + start + 10 + i * sizeof(u16), sizeof(index));
                if (index >= vtxCount) return fail();
            }
            const u32 size = 10 + idxBytes + vertexBytes;
            mPos = start + size;
            return Command{Command::Kind::DrawIndexed, mData + start, size,
                           DrawCmd{vtxCount, mData + start + 10 + idxBytes}};
        }
        default: {
            if (!isDraw(opcode) || left < 3) return fail();
            const u16 vtxCount = be16at(start + 1);
            const u32 size = 3 + u32(vtxCount) * mStride;
            if (size > left) return fail();
            mPos = start + size;
            return Command{Command::Kind::Draw, mData + start, size, DrawCmd{vtxCount, mData + start + 3}};
        }
        }
    }

private:
    const u8* mData;
    u32 mSize;
    u32 mPos = 0;
    u8 mStride;
    bool mFailed = false;
    static bool isDraw(u8 op) {
        return op == GX_QUADS || op == GX_TRIANGLES || op == GX_TRIANGLESTRIP || op == GX_TRIANGLEFAN ||
               op == GX_LINES || op == GX_LINESTRIP || op == GX_POINTS;
    }
    u16 be16at(u32 at) const { return u16((u16(mData[at]) << 8) | mData[at + 1]); }
    std::optional<Command> fail() {
        mFailed = true;
        return std::nullopt;
    }
    std::optional<Command> passthrough(u32 start, u32 size) {
        if (size > mSize - start) return fail();
        mPos = start + size;
        return Command{Command::Kind::Passthrough, mData + start, size, {}};
    }
};
}  // namespace nativedl
namespace dlread = nativedl;
#else
namespace dlread = aurora::gx::dl;
#endif

void set_display_list_copy(void*& displayList, u32& displayListSize, const u8* data, u32 size) {
    const u32 alignedSize = ALIGN_NEXT(size, 0x20);
    u8* newDL = JKR_NEW_ARRAY_ARGS(u8, alignedSize, 0x20);
    if (size != 0) {
        std::memcpy(newDL, data, size);
    }
    for (u32 i = size; i < alignedSize; i++) {
        newDL[i] = 0;
    }

    displayList = newDL;
    displayListSize = alignedSize;
    DCStoreRange(newDL, displayListSize);
}

}  // namespace
#endif

u32 J3DShapeDraw::countVertex(u32 stride) {
    u32 count = 0;
    u8* dlStart = (u8*)getDisplayList();

#if TARGET_PC
    dlread::Reader reader{dlStart, getDisplayListSize(), static_cast<u8>(stride)};
    while (const auto cmd = reader.next()) {
        if (cmd->kind != dlread::Command::Kind::Passthrough) {
            count += cmd->draw.vtxCount;
        }
    }
#else
    for (u8* dl = dlStart; (dl - dlStart) < getDisplayListSize();) {
        u8 cmd = *(u8*)dl;
        dl++;
        if (cmd != GX_TRIANGLEFAN && cmd != GX_TRIANGLESTRIP)
            break;
        int vtxNum = be16(*((u16*)(dl)));
        dl += 2;
        count += vtxNum;
        dl = (u8*)dl + stride * vtxNum;
    }
#endif

    return count;
}

#if TARGET_PC
void J3DShapeDraw::addTexMtxIndexInDL(u32 stride, u32 attrOffs, u32 valueBase) {
    u32 byteNum = countVertex(stride);
    u32 oldSize = mDisplayListSize;
    u32 newSize = ALIGN_NEXT(oldSize + byteNum, 0x20);
    u8* newDLStart = JKR_NEW_ARRAY_ARGS(u8, newSize, 0x20);
#if defined(DUSK_TARGET_3DS)
    if (newDLStart == NULL) OSPanic(__FILE__, __LINE__,
        "Native shape texture-matrix expansion failed: %lu", static_cast<unsigned long>(newSize));
#endif
    u8* oldDLStart = (u8*)mDisplayList;
    u8* newDL = newDLStart;

    dlread::Reader reader{oldDLStart, mDisplayListSize, static_cast<u8>(stride)};
    while (const auto cmd = reader.next()) {
        if (cmd->kind == dlread::Command::Kind::Passthrough) {
            std::memcpy(newDL, cmd->data, cmd->size);
            newDL += cmd->size;
            continue;
        }

        const auto& draw = cmd->draw;
        const u32 headerSize = draw.vertices - cmd->data;
        std::memcpy(newDL, cmd->data, headerSize);
        newDL += headerSize;

        for (u32 i = 0; i < draw.vtxCount; i++) {
            const u8* oldVtx = draw.vertices + stride * i;
            u8 pnmtxidx = oldVtx[0];
            std::memcpy(newDL, oldVtx, attrOffs);
            newDL += attrOffs;
            *newDL++ = valueBase + pnmtxidx;
            std::memcpy(newDL, oldVtx + attrOffs, stride - attrOffs);
            newDL += stride - attrOffs;
        }
    }
    if (reader.failed()) {
        // preserve the remainder untouched
        std::memcpy(newDL, oldDLStart + reader.pos(), mDisplayListSize - reader.pos());
        newDL += mDisplayListSize - reader.pos();
    }

    u32 realSize = ALIGN_NEXT((uintptr_t)newDL - (uintptr_t)newDLStart, 0x20);
    for (; (newDL - newDLStart) < newSize; newDL++)
        *newDL = 0;

    mDisplayListSize = realSize;
    mDisplayList = newDLStart;
    DCStoreRange(newDLStart, mDisplayListSize);
}
#else
void J3DShapeDraw::addTexMtxIndexInDL(u32 stride, u32 attrOffs, u32 valueBase) {
    u32 byteNum = countVertex(stride);
    u32 oldSize = mDisplayListSize;
    u32 newSize = ALIGN_NEXT(oldSize + byteNum, 0x20);
    u8* newDLStart = JKR_NEW_ARRAY_ARGS(u8, newSize, 0x20);
    u8* oldDLStart = (u8*)mDisplayList;
    u8* oldDL = oldDLStart;
    u8* newDL = newDLStart;

    for (; (oldDL - oldDLStart) < mDisplayListSize;) {
        // Copy command
        u8 cmd = *(u8*)oldDL;
        oldDL++;
        *newDL++ = cmd;

        if (cmd != GX_TRIANGLEFAN && cmd != GX_TRIANGLESTRIP)
            break;

        // Copy count
        int vtxNum = *(u16*)oldDL;
        oldDL += 2;
        *(u16*)newDL = vtxNum;
        newDL += 2;

        for (int i = 0; i < be16(vtxNum); i++) {
            u8* oldDLVtx = &oldDL[stride * i];
            u8 pnmtxidx = *oldDLVtx;
            memcpy(newDL, oldDLVtx, (int)attrOffs);
            newDL += attrOffs;
            *newDL++ = valueBase + pnmtxidx;
            memcpy(newDL, oldDLVtx + attrOffs, stride - attrOffs);
            newDL += (stride - attrOffs);
        }

        oldDL = (u8*)oldDL + stride * be16(vtxNum);
    }

    u32 realSize = ALIGN_NEXT((uintptr_t)newDL - (uintptr_t)newDLStart, 0x20);
    for (; (newDL - newDLStart) < newSize; newDL++)
        *newDL = 0;

    mDisplayListSize = realSize;
    mDisplayList = newDLStart;
    DCStoreRange(newDLStart, mDisplayListSize);
}
#endif

J3DShapeDraw::J3DShapeDraw(const u8* displayList, u32 displayListSize) {
#if TARGET_PC && !defined(DUSK_TARGET_3DS)
    set_display_list_copy(mDisplayList, mDisplayListSize, displayList, displayListSize);
#else
    mDisplayList = (void*)displayList;
    mDisplayListSize = displayListSize;
#endif
}

#if TARGET_PC
J3DShapeDraw::J3DShapeDraw(
    const u8* displayList, u32 displayListSize, const GXVtxDescList* vtxDesc) {
#if defined(DUSK_TARGET_3DS)
    // Native GX consumes original big-endian primitives directly. Borrow the
    // archive-owned display list as on GC; mutation already creates a new list.
    // Desktop optimization/copying duplicates every shape in fixed GC heaps.
    (void)vtxDesc;
    mDisplayList = const_cast<u8*>(displayList);
    mDisplayListSize = displayListSize;
#else
    if (const auto optimized = aurora::gx::dl::optimize(displayList, displayListSize, vtxDesc)) {
        set_display_list_copy(mDisplayList, mDisplayListSize, optimized->data(), optimized->size());
    } else {
        set_display_list_copy(mDisplayList, mDisplayListSize, displayList, displayListSize);
    }
#endif
}
#endif

void J3DShapeDraw::draw() const {
#if !defined(DUSK_PICA_GAME_DRAW)
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    GXCallDisplayList(mDisplayList, mDisplayListSize);
#endif
}

J3DShapeDraw::~J3DShapeDraw() {}
