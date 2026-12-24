#pragma once

namespace dusk::native {
// Only the upper HUD minimap uses the Copy2D area-map painter. Its colour
// pass and the producer may both be skipped while its alpha is exactly 0.
// Leave input, floor and event updates in the HUD's normal move phase.
struct MinimapVisibility {
    // The consumer observed a valid first redraw on both hardware trials
    // (046/047). Only zero alpha suppresses the upper Copy2D producer.
    static constexpr bool defaultEnabled=true;
    bool enabled{defaultEnabled};
    unsigned transparent{}, submitted{}, skipped{};
    unsigned reveals{}, displayed{}, refreshed{};
    const bool* hiddenOwner{};
    const bool* pendingOwner{};

    static bool visible(unsigned alpha,bool& published) {
        if(alpha)return true;
        // The next visible entry must bypass the ordinary redraw throttle.
        published=false;
        return false;
    }

    bool needsImage(unsigned alpha, bool& published) {
        // A request that never reached display must remain unconfirmed.
        pendingOwner=nullptr;
        if (!alpha) {
            ++transparent;
            if (enabled && !visible(alpha,published)) {
                hiddenOwner=&published;
                ++skipped;
                return false;
            }
        }
        if(alpha && hiddenOwner==&published){
            ++reveals;
            pendingOwner=&published;
        }
        hiddenOwner=nullptr;
        ++submitted;
        return true;
    }
    void atDisplay(const bool& published) {
        // Called by the HUD consumer, after the deferred Copy2D pass.
        if(pendingOwner==&published){
            ++displayed;
            if(published)++refreshed;
        }
        pendingOwner=nullptr;
    }
};
#if defined(DUSK_GAME_DIAGNOSTICS)
// Owned by the game thread from script setup through the exit report.
inline MinimapVisibility minimapVisibility;
#endif
}
