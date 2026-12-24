#pragma once
#include <cstdint>

namespace dusk::native::title_probe {
// The actor and the slot controller both run on the game thread. The
// actor publishes the actual input-ready state, including after playback.
inline bool keyWait{};
struct Loop {
    enum class Action { wait,logo,video,skip,back,fail };
    unsigned shots{},stable{};
    int last{-1};
    bool pressed{};
    Action observe(bool ready,unsigned frames,unsigned displayed,bool skip){
        if(frames){
            stable=0;
            if(frames!=3778 || shots==0)return Action::fail;
            if(displayed==~0u)return Action::wait; // Not primed yet.
            if(displayed>=frames)return Action::fail;
            const int frame=int(displayed);
            if(frame<last)return Action::fail;
            last=frame;
            constexpr int targets[]{120,960,2200};
            if(shots<=(skip?1u:3u)&&last>=targets[shots-1]){
                ++shots;
                return Action::video;
            }
            if(skip&&last>=180&&!pressed){
                pressed=true;return Action::skip;
            }
            return Action::wait;
        }
        if(!ready){stable=0;return Action::wait;}
        if(shots&&last<0)return Action::wait;
        if(++stable!=24)return Action::wait;
        if(!shots){++shots;return Action::logo;}
        const bool valid=skip ? (shots==2 && pressed && last>=180 && last<360) :
                                (shots==4 && !pressed && last>=3774);
        if(!valid)return Action::fail;
        ++shots;
        return Action::back;
    }
};
}
