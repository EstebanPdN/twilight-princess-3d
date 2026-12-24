// The game around the text Tools/3ds/test_draw_tick_steps.py cuts from the
// sources. No include guard: draw_tick_steps_test.cpp includes this file
// twice, in namespace port as the 3DS compiles the text and in namespace
// original as the GameCube did (TARGET_PC 0, no DUSK_TARGET_3DS).
#undef DUSK_EACH_TICK
#undef DUSK_EACH_UNDRAWN_TICK
#include "cut_macros.inc"

// ---- level emitters (d_particle.cpp) ---------------------------------------
struct JPABaseEmitter {
    int born = -1;
    bool alive = false;
    void playCalcEmitter() {}
    void stopCalcEmitter() {}
    void becomeImmortalEmitter() {}
    void becomeInvalidEmitter() { alive = false; }
    void quitImmortalEmitter() {}
};
struct dPa_levelEcallBack {};

class dPa_control_c {
public:
#include "cut_level_class.inc"
};
void dPa_control_c::level_c::emitter_c::cleanup() {
    mEmitter->becomeInvalidEmitter();
    mId = 0;
}
#include "cut_level.inc"

// Flames that actors set by their id, as dPa_control_c::set does.
struct Flames {
    dPa_control_c::level_c level;
    JPABaseEmitter pool[kFlames];
    u32 id[kFlames] = {};
    void set(int flame, int tick) {
        if (dPa_control_c::level_c::emitter_c* emitter = level.get(id[flame])) {
            emitter->onActive();
            return;
        }
        pool[flame].born = tick;
        pool[flame].alive = true;
        id[flame] = level.entry(1, &pool[flame], NULL);
    }
};

// ---- a blend whose pose is made in the draw (m_Do_ext.cpp) -----------------
struct Z2Creature {
    void framework(u32, s8) {}
    void updateAnime(f32, f32) {}
};
struct mDoExt_morf_c {
    struct {
        void update() {}
    } mFrameCtrl;
    f32 mCurMorf = 1.0f, mPrevMorf = 1.0f, mMorfStep = 0.0f, field_0x34 = 0.0f;
    void setMorf(f32 i_morf);
    void frameUpdate();
    f32 getFrame() { return 0.0f; }
    f32 getPlaySpeed() { return 1.0f; }
    BOOL isStop() { return false; }
};
struct mDoExt_McaMorfSO : mDoExt_morf_c {
    Z2Creature* mpSound = NULL;
    void* mpBas = NULL;
    int play(u32 param_0, s8 param_1);
#include "cut_morf_class.inc"
    // How much of the pose a blend started from is left in the drawn one.
    f32 share = 0.0f;
    void drawPose() {
        f32 lerp_factor = 1.0f;
        if (!(mCurMorf >= 1.0f)) {
#include "cut_morf_lerp.inc"
        }
        share *= 1.0f - lerp_factor;
    }
};
#include "cut_morf.inc"

// ---- the rain director (d_a_kytag06.cpp) -----------------------------------
struct dScnKy_env_light_c {
    int raincnt = 0;
} g_env_light;
static dScnKy_env_light_c* dKy_getEnvlight() { return &g_env_light; }
static void dKyw_rain_set(int) {}
struct kytag06_class {
    int mType = 4;
};
static void daKytag06_type_04_Execute(kytag06_class*);
#include "cut_rain.inc"
static void daKytag06_type_04_Execute(kytag06_class*) { dice_rain_minus(); }

// ---- ticks a draw looks for (d_a_demo00.cpp, d_s_logo.cpp) -----------------
static bool rippleTick() {
#include "cut_ripple.inc"
        return true;
    }
    return false;
}
struct Logo {
    u16 mTimer = 0;
    bool field_0x209 = false;
    int getProgressiveMode() { return 1; }
    void countDown() {
#include "cut_logo_timer.inc"
    }
    bool modeTick() {
#include "cut_logo.inc"
            return true;
        }
        return false;
    }
};

// ---- one value a draw steps ------------------------------------------------
struct Steps {
    f32 eased = 0.0f, chased = 0.0f, shown = 0.0f, after = 0.0f, loop = 0.0f, half = 0.0f;
    int fade = 0;
    // The three shapes the game's draws have: step and use, use and step, and
    // a step that is an if/else.
    void draw(f32 target, f32 scale, f32 most, f32 least, bool on) {
        DUSK_EACH_TICK cLib_addCalc(&eased, target, scale, most, least);
        DUSK_EACH_TICK
        if (on) {
            fade++;
        } else {
            fade--;
        }
        DUSK_EACH_UNDRAWN_TICK cLib_chaseF(&after, target, most);
        shown = after;
        cLib_chaseF(&after, target, most);
        if (on)
            DUSK_EACH_TICK cLib_chaseF(&chased, target, most);
        else
            chased = 0.0f;
    }
    // Message icons and menu cursors: the desktop's scaled frame on the 3DS.
    void drawLoop(f32 length) {
#if TARGET_PC
        dusk::vdt::advance_looping_frame(loop, 1.0f, length);
        dusk::vdt::advance_looping_frame(half, 0.5f, length);
#else
        loop++;
        if (loop >= length) {
            loop = 0;
        }
        half += 0.5f;
        if (half >= length) {
            half -= length;
        }
#endif
    }
};
