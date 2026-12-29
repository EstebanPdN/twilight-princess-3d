#pragma once
#include "d/d_com_inf_game.h"
#include "m_Do/m_Do_graphic.h"
#include "helpers/mirror_mode.h"
#include "../../platforms/3ds/native/game_draw_api.hpp"
extern "C" bool duskNativeGameDrawBegin(void** target);
extern "C" void duskNativeGameDrawEnd(void);
extern "C" bool duskNativeQueuedPassBegin(void** target);
extern "C" void duskNativeQueuedPassEnd(void);

// `queued`: the pass's draws go to the second-core queue (game::queuing);
// otherwise this thread holds the GPU until endNativeWorldPass. Without
// `queued`, always the latter. False: no pass was left open.
inline bool beginNativeWorldPass(bool* queued = nullptr) {
    using namespace dusk::pica;
    auto* view=dComIfGd_getView();
    auto* port=dComIfGd_getViewport();
    void* target=nullptr;
    if (!view || !port) return false;
    bool queue = queued && duskNativeQueuedPassBegin(&target);
    if (!queue && !duskNativeGameDrawBegin(&target)) return false;
    Matrix projection;
    for (unsigned r=0;r<4;++r)
        for (unsigned c=0;c<4;++c) projection[r][c]=view->projMtx[r][c];
    const CameraRegion region{float(FB_WIDTH),float(FB_HEIGHT),port->x_orig,port->y_orig,
                             port->width,port->height,port->near_z,port->far_z};
    if (!game::publishCamera(target,projection,region,dusk::mirrorMode())) {
        queue ? duskNativeQueuedPassEnd() : duskNativeGameDrawEnd();
        return false;
    }
    if (queue && !game::beginQueuedPass(target)) {
        game::refusedQueuedPass();
        duskNativeQueuedPassEnd();
        queue = false;
        if (!duskNativeGameDrawBegin(&target)) return false;
    }
    if (queued) *queued = queue;
    if (queue || game::target(target)) return true;
    duskNativeGameDrawEnd();
    return false;
}
inline void endNativeWorldPass(bool queued) {
    if (!queued) {
        duskNativeGameDrawEnd();
        return;
    }
    dusk::pica::game::endQueuedPass();
    duskNativeQueuedPassEnd();
}

