#pragma once
// The pace of the original logic on the native loop (game_startup.cpp).
#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace dusk::native {

// The original logic runs one tick for every two refreshes of the screen (one
// in the logo scene, which asks for 60 a second), whatever the picture rate.
// A picture that took longer than one tick is followed by the
// ticks it owes (at most maxTicks per picture, so pictures never fall below
// about a quarter of the logic rate); a stall of more than staleTicks
// (loading, a dump, the HOME menu) is not caught up. Alpha 0 ran one tick per
// picture: at the console's ~14 pictures per second the whole game, its
// cutscene cameras included, ran at 47 % of its speed.
//
// tick-pace.txt (SD, read at start) changes that, words separated by spaces:
// - fixed=N (1-4): every picture carries exactly N ticks, whatever its time.
//   For comparisons only: two runs with the same input then run the same
//   ticks, drawn and undrawn, picture for picture (the game's speed follows
//   the picture rate, as with real-speed-off.txt).
// - cap=N (1-4) debt=M: at most N ticks per picture; ticks owed beyond that
//   wait for the next pictures, and when M pictures in a row could not pay
//   them they are dropped (the game's clock falls behind real time by them).
//   Without the file: cap=4 and the debt waits until it exceeds staleTicks.
// - wait=0: a picture that comes before its tick is not held back (the
//   behaviour up to Alpha 27, see ahead()).
// - timer=1: 30.000 ticks per second of the system's clock (the behaviour up
//   to 2026-12-22). The screen shows 59.83 refreshes a second, so a game that
//   kept up with it drew 29.92 pictures and had to give one in 355 two ticks:
//   a jump and a second tick's work every 12 s. And the clock ran on from the
//   place in the refresh where it had been anchored, often late in it, so that
//   the loop could sleep past the refresh at which its paint should start.
//   In refreshes both are gone (RefreshClock): the logic runs 0.18 % slower
//   than the GameCube's 29.97 ticks a second, before it was 0.1 % faster. Its
//   sound plays 0.09 % slower here (32,000 samples a second, 32,028 there), so
//   scenes keep closer to their music than they did.
//
// A picture always carries at least one tick. Up to Alpha 27 a picture shorter
// than a tick carried one anyway and its lead was forgiven, so in light scenes
// the game ran ahead of real time (101-102 % game speed; a run of
// single-refresh pictures would run it at 200 %). Counterexample I-PACE-1 of
// tests/logic_pace_property_test.cpp. Now the loop first waits ahead() clock
// ticks: no picture starts before its tick, and the game never runs more than
// the tick in progress ahead of real time.
struct LogicPace {
    static constexpr unsigned maxTicks=4,staleTicks=8;
    std::uint64_t frequency{};  // clock ticks per second
    std::uint64_t period{},clock{};bool anchored{};
    bool timer{};
    unsigned fixed{},cap{maxTicks},debtPictures{~0u},cappedRun{};
    bool waitForTick{true};
    // Census of the pictures since the last report.
    unsigned byTicks[maxTicks+1]{},capped{},dropped{},waited{};
    std::uint64_t waitedMicros{};
    // What a tick lasts: `length` units of a clock that counts `perSecond` of
    // them. Another clock starts anew, as after a stall.
    void measure(std::uint64_t perSecond,std::uint64_t length){
        if(frequency!=perSecond)reset();
        frequency=perSecond;period=length;
    }
    // Clock ticks to wait before calling due(now) so that the picture does not
    // start before its tick; 0 when it is late or on time, before the first
    // picture, with fixed= or with wait=0. Never more than one period.
    std::uint64_t ahead(std::uint64_t now) const {
        if(fixed||!waitForTick||!anchored||!period||now<clock)return 0;
        const std::uint64_t next=clock+period;
        return next>now?next-now:0;
    }
    // Count a wait the caller made (for the report line).
    void countWait(std::uint64_t clockTicks){if(clockTicks){++waited;waitedMicros+=clockTicks*1000000/frequency;}}
    unsigned due(std::uint64_t now){
        if(fixed){byTicks[fixed]++;return fixed;}
        if(!period)period=frequency/30;
        if(!anchored||now<clock){clock=now-period;anchored=true;}
        std::uint64_t owed=(now-clock)/period;
        if(owed>staleTicks){clock=now-period;owed=1;}
        const unsigned ticks=owed<1?1:owed>cap?cap:unsigned(owed);
        // Running ahead of real time earns no credit for later pictures.
        clock+=ticks*period;if(clock>now)clock=now;
        if(owed>ticks){
            capped++;
            if(++cappedRun>debtPictures){
                const std::uint64_t left=(now-clock)/period;
                dropped+=unsigned(left);clock+=left*period;cappedRun=0;
            }
        }else cappedRun=0;
        byTicks[ticks]++;
        return ticks;
    }
    unsigned locked(unsigned ticks){++byTicks[ticks];return ticks;}
    void reset(){anchored=false;cappedRun=0;}
    // One log line for the pictures since the last report, then a new count.
    template<class Print> void report(Print print){
        const unsigned waitedMs=unsigned(waitedMicros/1000);
        print("Native logic pace, last pictures: by ticks 1/2/3/4 %u/%u/%u/%u; capped %u, ticks dropped %u, waited for the tick %u (%u ms) (cap %u%s%s)\n",
            byTicks[1],byTicks[2],byTicks[3],byTicks[4],capped,dropped,waited,waitedMs,fixed?fixed:cap,fixed?" fixed":"",
            waitForTick?"":", wait=0");
        for(auto& n:byTicks)n=0;
        capped=dropped=waited=0;waitedMicros=0;
    }
};

// The refreshes of the screen as the clock of LogicPace. A picture belongs to
// the refresh at which its paint can start: `interval` refreshes after the
// last paint's start (the display wait of video_retrace.cpp sees to that), or
// now, if that has passed. So a picture in time carries one tick, always, and
// one that comes a refresh late leaves half a tick for the next late one.
struct RefreshClock {
    std::uint64_t now{};bool known{};
    // `count`: the refreshes so far (32 bits, it wraps). `painted`: a paint has
    // started since the last picture, at refresh `paintedAt`.
    std::uint64_t picture(std::uint32_t count,bool painted,std::uint32_t paintedAt,unsigned interval){
        if(!known){now=(std::uint64_t(1)<<32)|count;known=true;} // never within a tick of 0
        else now+=std::int64_t(std::bit_cast<std::int32_t>(count-std::uint32_t(now)));
        if(!painted)return now;
        const auto left=std::bit_cast<std::int32_t>(paintedAt+interval-count);
        return left>0?now+unsigned(left):now;
    }
};

// Release a completed LCD transfer on a refresh boundary. The simulation
// advances by one original tick per two refreshes, including the half-tick
// carried between 20 Hz pictures. Missed slots are paid on subsequent
// pictures up to the ordinary catch-up cap. A long stall re-anchors.
struct PicturePace {
    static constexpr unsigned staleRefreshes = 2 * LogicPace::staleTicks;
    unsigned refreshes{}, period{}, half{}, debt{}, slow{}, fast{};
    bool automatic{}, anchored{},presentWhenLate{};
    std::uint32_t last{};
    std::uint64_t lastTick{};
    unsigned pictures{}, accountedTicks{}, elapsedRefreshes{}, missedSlots{};

    bool enabled() const { return refreshes != 0; }
    void reset(){
        anchored=false;half=debt=slow=fast=0;
    }
    unsigned begin(std::uint32_t now,std::uint64_t tick){
        if(!anchored){last=now;lastTick=tick;anchored=true;}
        period=refreshes;
        const unsigned due=period+half+debt;
        const unsigned ticks=std::min(due/2,LogicPace::maxTicks);
        half=due%2;
        debt=due-(ticks*2+half);
        accountedTicks+=ticks;
        return ticks;
    }
    std::uint32_t target(std::uint32_t ready) const {
        const auto late=std::bit_cast<std::int32_t>(ready-last-period);
        if(late<=0||unsigned(late)>staleRefreshes)return late<=0?last+period:ready;
        // A late image is already past the minimum interval. Accept this
        // refresh instead of extending a three-refresh picture to four.
        // presented() carries the extra refresh into the logic clock.
        if(presentWhenLate)return ready;
        // Keep the phase when a single expensive picture missed its slot.
        return last+period+(unsigned(late)+period-1)/period*period;
    }
    void presented(std::uint32_t now,std::uint64_t nowTick,std::uint64_t readyTick,std::uint64_t ticksPerRefresh){
        const unsigned elapsed=now-last;
        ++pictures;
        if(elapsed>period+staleRefreshes){
            half=debt=slow=fast=0;
        }else{
            elapsedRefreshes+=elapsed;
            if(elapsed>period){
                debt=std::min(staleRefreshes,debt+elapsed-period);
                missedSlots+=(elapsed-1)/period;
            }
            if(automatic){
                const auto work=readyTick-lastTick;
                // Degrade quickly when completion repeatedly misses the
                // budget. Recover only after a sustained margin at the
                // faster rate. Both decisions use time before the swap wait.
                if(work*10>ticksPerRefresh*(period*10-2))slow+=2;
                else if(slow)--slow;
                fast=work*10<ticksPerRefresh*(period*10-16)?fast+1:0;
                if(slow>=8&&refreshes<4){++refreshes;slow=fast=0;}
                else if(fast>=90&&refreshes>2){--refreshes;slow=fast=0;}
            }
        }
        last=now;lastTick=nowTick;
    }
    template<class Print> void report(Print print){
        if(!pictures)return;
        print("Native picture lock: interval=%u pictures=%u ticks=%u refreshes=%u skipped_slots=%u pending_refreshes=%u\n",
            refreshes,pictures,accountedTicks,elapsedRefreshes,missedSlots,debt+half);
        pictures=accountedTicks=elapsedRefreshes=missedSlots=0;
    }
};

inline bool parsePicturePace(const char* text,PicturePace& pace){
    char word[8]{},tail{};
    if(std::sscanf(text," %7s %c",word,&tail)!=1)return false;
    const bool immediate=!std::strcmp(word,"30flex");
    const bool automatic=!std::strcmp(word,"auto");
    if(!std::strcmp(word,"30")||immediate)pace.refreshes=2;
    else if(!std::strcmp(word,"20")||automatic)pace.refreshes=3;
    else if(!std::strcmp(word,"15"))pace.refreshes=4;
    else return false;
    pace.automatic=automatic;
    pace.presentWhenLate=immediate;
    return true;
}
// The words of tick-pace.txt ("fixed=N", "cap=N debt=M", "wait=0", "timer=1"); unknown words and
// values out of range are left out.
inline void parseLogicPace(const char* words,LogicPace& pace){
    unsigned value=0,debt=0;
    if(const char* at=std::strstr(words,"fixed=");at&&std::sscanf(at+6,"%u",&value)==1&&value>=1&&value<=LogicPace::maxTicks)
        pace.fixed=value;
    if(const char* at=std::strstr(words,"cap=");at&&std::sscanf(at+4,"%u",&value)==1&&value>=1&&value<=LogicPace::maxTicks)
        pace.cap=value;
    if(const char* at=std::strstr(words,"debt=");at&&std::sscanf(at+5,"%u",&debt)==1)pace.debtPictures=debt;
    if(const char* at=std::strstr(words,"wait=");at&&std::sscanf(at+5,"%u",&value)==1&&value<=1)pace.waitForTick=value!=0;
    if(const char* at=std::strstr(words,"timer=");at&&std::sscanf(at+6,"%u",&value)==1&&value<=1)pace.timer=value!=0;
}

}  // namespace dusk::native
