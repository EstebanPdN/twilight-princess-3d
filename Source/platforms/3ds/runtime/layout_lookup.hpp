#pragma once
#include <array>
#include <atomic>
#include <cstdint>

namespace dusk::native::layout_lookup {
// One instance per J2D material block. Archive pointers are borrowed only
// for the synchronous creation loop. Each destination still builds its
// own TEV block, texture object, font and pane state.
// On in every build (New 3DS): mode 1 reuses the
// resource. Diagnostic builds report DLLAYOUTLOOKUP and take
// layout-lookup.txt: 0 the original lookups, 1 reuse, 2 compare.
struct Statistics {
    // 0 control, 1 reuse, 2 compare, 3 disabled.
    std::atomic<unsigned> mode{1};
    std::atomic<unsigned> blocks{},requests{},hits{},reused{},checked{},different{},unresolved{};
};
inline Statistics totals;
struct Window {
    unsigned mode{};
    unsigned requests{},hits{},reused{},checked{},different{},unresolved{};
    const void* owner{};
    const void* textures{};
    const void* fonts{};
    std::array<void*,64> texture{};
    std::array<void*,8> font{};

    Window():mode(totals.mode.load(std::memory_order_relaxed)){}
    Window(const Window&)=delete;
    Window& operator=(const Window&)=delete;
    ~Window(){
        if(!requests)return;
        totals.blocks.fetch_add(1,std::memory_order_relaxed);
        const auto add=[](auto& dest,unsigned n){if(n)dest.fetch_add(n,std::memory_order_relaxed);};
        add(totals.requests,requests);add(totals.hits,hits);add(totals.reused,reused);
        add(totals.checked,checked);add(totals.different,different);add(totals.unresolved,unresolved);
    }
    template<bool image,class Loader>
    void* read(const void* archive,const void* table,unsigned index,unsigned type,Loader&& original){
        // Only TEV references resolved through the current archive. A
        // global or missing resource still follows its full fallback chain.
        if(mode>2||!archive||!table||(type!=2&&type!=3)||index>=(image?texture.size():font.size()))
            return original();
        auto& identity=image?textures:fonts;
        if(!owner)owner=archive;
        if(!identity)identity=table;
        if(owner!=archive||identity!=table||different)return original();
        ++requests;
        if(!mode)return original();
        auto& stored=image?texture[index]:font[index];
        if(!stored){
            stored=original();
            if(!stored)++unresolved;
            return stored;
        }
        ++hits;
        if(mode==1){++reused;return stored;}
        void* actual=original();
        ++checked;
        if(stored!=actual)++different;
        return actual;
    }
};
}
