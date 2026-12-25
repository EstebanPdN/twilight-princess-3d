/**
 * f_pc_draw.cpp
 * Framework - Process Draw
 */

#if defined(DUSK_TARGET_3DS)
#include "../../platforms/3ds/runtime/gx_profile.hpp"
#include "d/d_native_lod.h"
#endif
#include "f_pc/f_pc_draw.h"
#include "SSystem/SComponent/c_API_graphic.h"
#include "f_pc/f_pc_leaf.h"
#include "f_pc/f_pc_node.h"
#include "f_pc/f_pc_pause.h"
#if defined(DUSK_TARGET_3DS)
#include "SSystem/SComponent/c_tag.h"
#include "dusk/game_clock.h"
#include "f_op/f_op_draw_iter.h"
#endif

#if TARGET_PC
#if !defined(DUSK_TARGET_3DS)
#include "dusk/logging.h"
#endif
#endif

int fpcDw_Execute(base_process_class* i_proc) {
    if (!fpcPause_IsEnable(i_proc, 2)) {
        layer_class* save_layer;
        int ret;
        process_method_func draw_func;
    
        save_layer = fpcLy_CurrentLayer();
        if (fpcBs_Is_JustOfType(g_fpcLf_type, i_proc->subtype)) {
            draw_func = ((leafdraw_method_class*)i_proc->methods)->draw_method;
        } else {
            draw_func = ((nodedraw_method_class*)i_proc->methods)->draw_method;
        }
    
        fpcLy_SetCurrentLayer(i_proc->layer_tag.layer);
#if defined(DUSK_TARGET_3DS)
        dusk::native::GxProcessProfileScope processProfile(1, i_proc->profname);
        // The level of detail asks whose models are being entered (a scene
        // draws its children inside its own draw: restore the outer owner).
        const void* const save_owner = dNativeLod::drawOwner;
        const short save_name = dNativeLod::drawOwnerName;
        dNativeLod::drawOwner = i_proc;
        dNativeLod::drawOwnerName = i_proc->profname;
#endif
        ret = draw_func(i_proc);
#if defined(DUSK_TARGET_3DS)
        dNativeLod::drawOwner = save_owner;
        dNativeLod::drawOwnerName = save_name;
#endif
        fpcLy_SetCurrentLayer(save_layer);
        return ret;
    }

    return 0;
}

#if defined(DUSK_TARGET_3DS)
// fpcM_Draw for every draw tag, in the order of fopDwIt (the next tag is read
// after the draw). The steps of fpcDw_Execute, fpcLf_Draw, fpcLf_DrawMethod
// and fpcMtd_Method in one place: about a hundred actors a picture went
// through eight small functions each to reach their draw method.
void fpcDw_ExecuteTags() {
    layer_class* const save_layer = fpcLy_CurrentLayer();
    const void* const save_owner = dNativeLod::drawOwner;
    const short save_name = dNativeLod::drawOwnerName;
    for (create_tag_class* tag = fopDwIt_Begin(); tag != NULL; tag = fopDwIt_Next(tag)) {
        base_process_class* const proc = (base_process_class*)tag->mpTagData;
        if ((proc->pause_flag & 2) != 0) {
            continue;
        }
        process_method_func draw_func;
        if (fpcBs_Is_JustOfType(g_fpcLf_type, proc->subtype)) {
            draw_func = ((leafdraw_method_class*)proc->methods)->draw_method;
            if (draw_func == (process_method_func)fpcLf_Draw) {
                leafdraw_class* const leaf = (leafdraw_class*)proc;
                if ((!leaf->draw_interp_frame && !dusk::game_clock::is_sim_frame()) || leaf->unk_0xBC != 0) {
                    continue;
                }
                draw_func = leaf->leaf_methods->draw_method;
                if (draw_func == NULL) {
                    continue;
                }
            }
        } else {
            draw_func = ((nodedraw_method_class*)proc->methods)->draw_method;
        }
        fpcLy_SetCurrentLayer(proc->layer_tag.layer);
        dusk::native::GxProcessProfileScope processProfile(1, proc->profname);
        dNativeLod::drawOwner = proc;
        dNativeLod::drawOwnerName = proc->profname;
        draw_func(proc);
    }
    dNativeLod::drawOwner = save_owner;
    dNativeLod::drawOwnerName = save_name;
    fpcLy_SetCurrentLayer(save_layer);
}
#endif

int fpcDw_Handler(fpcDw_HandlerFuncFunc i_iterHandler, fpcDw_HandlerFunc i_func) {
#if !defined(DUSK_TARGET_3DS)
    static int sDwLogCount = 0;
#endif
    int ret;
#if !defined(DUSK_TARGET_3DS)
    if (sDwLogCount < 5) { DuskLog.debug("fpcDw_Handler: before BeforeOfDraw"); }
#endif
    cAPIGph_BeforeOfDraw();
#if !defined(DUSK_TARGET_3DS)
    if (sDwLogCount < 5) { DuskLog.debug("fpcDw_Handler: before draw iteration"); }
#endif
    ret = i_iterHandler(i_func);
#if !defined(DUSK_TARGET_3DS)
    if (sDwLogCount < 5) { DuskLog.debug("fpcDw_Handler: before AfterOfDraw"); }
#endif
    cAPIGph_AfterOfDraw();
#if !defined(DUSK_TARGET_3DS)
    if (sDwLogCount < 5) { DuskLog.debug("fpcDw_Handler: done"); }
#endif
#if !defined(DUSK_TARGET_3DS)
    sDwLogCount++;
#endif
    return ret;
}
