#pragma once
// The display list of a lit cloth (m_Do_ext.cpp mDoExt_nativeClothDraw:
// Ganondorf's cape, the flags) as shared corners and triangles over them.
//
// The GameCube drew such a list as it stands: GX_TRIANGLESTRIP (or
// GX_TRIANGLES, GX_TRIANGLEFAN) of 8-bit position, normal and texture
// coordinate indices, each vertex fetched from the CPU's arrays and lit per
// vertex by the transform unit. The cape's list names its 169 points about
// five times each (twelve strips of 26). The native draw lit and built every
// corner of every triangle; drawn indexed, each (position, normal,
// coordinate) triple is lit and built once and the triangles index it: the
// same corners, the same triangles in the same order and winding.
#include <cstdint>
#include <cstring>

namespace dusk::pica::cloth {

// gx.h GX_TRIANGLES, GX_TRIANGLESTRIP, GX_TRIANGLEFAN.
inline constexpr std::uint8_t triangles = 0x90, triangleStrip = 0x98, triangleFan = 0xa0;

struct Indexed {
    static constexpr unsigned maxUnique = 256, maxIndices = 1536, maxRun = 512;
    // The unique triples (position, normal, coordinate) in first use order.
    std::uint8_t key[maxUnique][3];
    std::uint16_t next[maxUnique];  // chain of triples with the same position
    std::uint16_t head[256];        // first triple of each position (0xffff: none)
    std::uint16_t run[maxRun];      // one primitive's vertices as triples
    std::uint16_t index[maxIndices];
    unsigned unique, indices;
};

// The list's triangles (up to the first other command, GX_NOP padding) as
// three triple numbers each, in the order and winding the corner-by-corner
// draw uses (a strip's odd triangles swap their first two corners). Only the
// vertices a triangle uses become triples. False: a list cut inside a
// primitive (the corner draw refuses it too) or one larger than this form
// holds (the caller draws corner by corner).
inline bool index(Indexed& out, const std::uint8_t* dl, std::uint32_t size) {
    std::memset(out.head, 0xff, sizeof out.head);
    out.unique = 0;
    out.indices = 0;
    if (dl == nullptr) {
        return false;
    }
    const std::uint8_t* end = dl + size;
    while (dl + 3 <= end) {
        const std::uint8_t op = dl[0] & 0xf8;
        if (op != triangleStrip && op != triangles && op != triangleFan) {
            break;
        }
        const std::uint32_t vertices = (std::uint32_t(dl[1]) << 8) | dl[2];
        const std::uint8_t* v = dl + 3;
        if (std::uint32_t(end - v) / 3 < vertices) {
            return false;
        }
        dl = v + vertices * 3;
        const std::uint32_t count = op == triangles ? vertices / 3 : vertices >= 3 ? vertices - 2 : 0;
        if (count == 0) {
            continue;
        }
        const std::uint32_t used = op == triangles ? count * 3 : vertices;
        if (used > Indexed::maxRun || out.indices + count * 3 > Indexed::maxIndices) {
            return false;
        }
        for (std::uint32_t i = 0; i < used; i++) {
            const std::uint8_t* k = v + i * 3;
            std::uint16_t e = out.head[k[0]];
            while (e != 0xffff && (out.key[e][1] != k[1] || out.key[e][2] != k[2])) {
                e = out.next[e];
            }
            if (e == 0xffff) {
                if (out.unique >= Indexed::maxUnique) {
                    return false;
                }
                e = std::uint16_t(out.unique++);
                out.key[e][0] = k[0];
                out.key[e][1] = k[1];
                out.key[e][2] = k[2];
                out.next[e] = out.head[k[0]];
                out.head[k[0]] = e;
            }
            out.run[i] = e;
        }
        std::uint16_t* x = out.index + out.indices;
        for (std::uint32_t t = 0; t < count; t++) {
            if (op == triangles) {
                *x++ = out.run[t * 3];
                *x++ = out.run[t * 3 + 1];
                *x++ = out.run[t * 3 + 2];
            } else if (op == triangleFan) {
                *x++ = out.run[0];
                *x++ = out.run[t + 1];
                *x++ = out.run[t + 2];
            } else if ((t & 1) == 0) {
                *x++ = out.run[t];
                *x++ = out.run[t + 1];
                *x++ = out.run[t + 2];
            } else {
                *x++ = out.run[t + 1];
                *x++ = out.run[t];
                *x++ = out.run[t + 2];
            }
        }
        out.indices += count * 3;
    }
    return true;
}

}  // namespace dusk::pica::cloth
