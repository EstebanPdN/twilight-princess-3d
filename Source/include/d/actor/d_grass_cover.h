#pragma once

#include "d/d_native_lod.h"

namespace dNativeLod {

// Grass keeps its X/Z until removed. Remember only empty footprints so
// stationary props outside grass don't walk the room's list every picture.
// Never cache pointers, ground height, cut state or a previous picture's fade.
class GrassCover {
    struct Empty {
        unsigned revision;
        int room;
        float x, z, radius;
    };
    Empty empty[64]{};
    unsigned revision = 1;

public:
    void added() { ++revision; }

    template<class Blade, class Point>
    unsigned limit(unsigned actor, int room, const Blade* first, const Point& pos, float radius) {
        auto& slot = empty[actor % 64];
        if (slot.revision == revision && slot.room == room && slot.x == pos.x &&
            slot.z == pos.z && slot.radius == radius) return 255;

        bool overlap = false;
        unsigned opacity = 255;
        for (auto* blade = first; blade; blade = blade->mp_next) {
            const float dx = pos.x - blade->m_pos.x;
            if (std::abs(dx) > radius) continue;
            const float dz = pos.z - blade->m_pos.z;
            if (dx * dx + dz * dz > radius * radius) continue;
            overlap = true;
            if (!blade->m_state || blade->field_0x02 < 0 ||
                std::abs(pos.y - blade->m_pos.y) > radius) continue;
            // The frustum test can short-circuit before mDrawOpacity is written.
            if ((blade->field_0x01 & 2) || !blade->mDrawOpacity) return 0;
            const unsigned level = foliageRunLevelIndex(blade->mDrawOpacity);
            opacity = std::min(opacity, kFoliageRunLevels[level]);
        }
        if (!overlap) slot = {revision, room, pos.x, pos.z, radius};
        return opacity;
    }
};

} // namespace dNativeLod

#if defined(DUSK_TARGET_3DS)
#include "d/d_native_actor_fade.h"

namespace dNativeLod {
unsigned grassCoverOpacity(fopAc_ac_c* actor, float radius);
}
#endif
