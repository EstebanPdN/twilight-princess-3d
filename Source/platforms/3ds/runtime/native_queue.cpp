#include "native_queue.hpp"
#include <algorithm>
#include <cstring>

// Record layout (words; every record starts on an 8-byte boundary, so its
// payload does too): [header: kind | words << 8][payload bytes]
//   draw, passEnd, bloom: [payload ...]
//   call:                 [pad][function, two words][arguments ...]
// A wrap record is the header alone: the consumer goes on at word 0.
namespace dusk::native::drawqueue {
namespace {
Queue theQueue;
constexpr std::size_t functionWords=2;
static_assert(sizeof(CallFunction)<=functionWords*4);
constexpr std::size_t even(std::size_t words){return (words+1)&~std::size_t(1);}
struct Consuming {
    bool& flag;const bool before;
    explicit Consuming(bool& value):flag(value),before(value){flag=true;}
    ~Consuming(){flag=before;}
};
}
thread_local bool Queue::consumer_=false;
Queue& queue(){return theQueue;}

bool Queue::start(Mode mode,void* storage,std::size_t bytes,const Runner& runner,const Platform& platform){
    if(mode_!=Mode::off||mode==Mode::off||!storage||bytes<minimumStorage||reinterpret_cast<std::uintptr_t>(storage)%8||
       !runner.draw||!runner.target||!runner.fail)return false;
    if(mode==Mode::threaded&&(!platform.wakeWorker||!platform.waitForWorker||!platform.workerProgress||!platform.workerIdle||
                              !platform.gpuToWorker||!platform.gpuToGame))return false;
    ring_=static_cast<std::uint32_t*>(storage);
    capacity_=std::uint32_t((bytes/4)&~std::size_t(1));
    runner_=runner;platform_=platform;
    head_=tail_=lapEnd_=0;shortLap_=capacity_/shortLapPart;
    head.store(0);tail.store(0);owned_.store(false);loanCount_=0;
    park_.store(running);stopping_.store(false);workerSleeping_.store(false);gameWaiting_.store(false);pictureWaiting_.store(false);
    overlapping_.store(false);drainNotice_.store(false);drainedBusy_.store(false);gameWants_.store(false);
    counters_={};
    mode_=mode;accepting_=true;
    return true;
}
bool Queue::deferInstead(){
    if(mode_!=Mode::threaded||owned_.load()||head_!=tail.load())return false;
    mode_=Mode::deferred;return true;
}
bool Queue::job(Kind kind,const void* arguments,std::size_t bytes){
    if(kind!=Kind::passEnd&&kind!=Kind::bloom)return false;
    return put(kind,arguments,bytes,nullptr);
}
bool Queue::call(CallFunction function,const void* arguments,std::size_t bytes){
    if(!function||bytes>maxCallBytes||(bytes&&!arguments))return false;
    return put(Kind::call,arguments,bytes,function);
}
bool Queue::put(Kind kind,const void* payload,std::size_t bytes,CallFunction function){
    if(!accepting()||(bytes&&!payload))return false;
    if(draft_)return false;
    const std::size_t front=kind==Kind::call?2+functionWords:2;
    const std::size_t words=even(front+(bytes+3)/4);
    if(words>=capacity_/2)return false;
    std::uint32_t* const at=reserve(words);
    if(!at){++counters_.damaged;return false;}
    at[0]=header(kind,words);at[1]=std::uint32_t(bytes);
    if(kind==Kind::call){at[2]=0;at[2+functionWords-1]=0;std::memcpy(at+2,&function,sizeof(function));}
    if(bytes)std::memcpy(at+front,payload,bytes);
    advance(words);
    if(kind==Kind::draw)++counters_.queued;
    counters_.bytes+=bytes;
    publish();
    return true;
}
Queue::Draft::Draft(Queue& q,std::size_t maximum){
    if(!maximum||!q.accepting()||q.draft_||maximum>q.capacity_*2ull)return;
    const auto words=even(2+(maximum+3)/4);
    if(words>=q.capacity_/2)return;
    consumed_=q.tail.load(std::memory_order_acquire);
    const auto at=q.place(consumed_,words);
    if(at==nowhere)return;
    queue_=&q;capacity_=maximum;q.draft_=true;atStart_=at!=q.head_;
    body_=reinterpret_cast<std::byte*>(q.ring_+at+2);
}
bool Queue::Draft::commit(std::size_t bytes){
    if(!queue_||!bytes||bytes>capacity_||!queue_->accepting())return false;
    auto& q=*queue_;
    const auto words=even(2+(bytes+3)/4);
    // The sole producer has not moved. The consumer can only have made
    // more space since the acquire above. No callback can see a partial
    // draw and the queue never counts unused bytes as part of a record.
    auto* p=q.ring_+(atStart_?0:q.head_);
    if(reinterpret_cast<std::byte*>(p+2)!=body_)return false;
    p[0]=header(Kind::draw,words);p[1]=std::uint32_t(bytes);
    if(atStart_)q.startOver();
    auto& c=q.counters_;
    const std::uint64_t peak=q.waiting(consumed_)+words;
    if(peak>c.ringPeakWords)c.ringPeakWords=peak;
    q.advance(words);
    ++c.queued;c.bytes+=bytes;
    cancel();
    q.publish();
    return true;
}
[[gnu::noinline]] std::uint32_t Queue::placeAtLapEnd(std::uint32_t consumed,std::size_t words)const{
    if(head_>=consumed&&consumed>words)return 0;
    return (head_>=consumed?capacity_:consumed)-head_>words?head_:nowhere;
}
// Ends the lap. The consumer reads the wrap record after it acquires the head
// that the record at the start publishes.
[[gnu::noinline]] void Queue::startOver(){
    if(head_==tail.load(std::memory_order_acquire)){
        loanCount_=0; // everything is drawn
        if(head_>=shortLap_)++counters_.shortLaps;
    }
    ring_[head_]=header(Kind::wrap,1);lapEnd_=head_;head_=0;++counters_.wraps;
}
void Queue::advance(std::size_t words){
    head_+=std::uint32_t(words);
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    if(head_>highest_)highest_=head_;
#endif
}
std::uint32_t* Queue::reserve(std::size_t words){
    for(;;){
        const std::uint32_t t=tail.load(std::memory_order_acquire);
        if(const auto at=place(t,words);at!=nowhere){
            if(at!=head_)startOver();
            const std::uint64_t queuedWords=waiting(t)+words;
            if(queuedWords>counters_.ringPeakWords)counters_.ringPeakWords=queuedWords;
            return ring_+head_;
        }
        ++counters_.ringFull;
        if(owned_.load())drain(SyncCause::ringFull,partialDrain_&&mode_==Mode::threaded?words:0);
        else if(tail.load()==t)return nullptr; // nothing queued and still no room
    }
}
bool Queue::roomFor(std::size_t words)const{
    const std::uint32_t t=tail_;
    if(head_>=t)return capacity_-head_>words||t>words;
    return t-head_>words;
}
void Queue::publish(){
    if(!owned_.load(std::memory_order_relaxed)){owned_.store(true);if(platform_.gpuToWorker)platform_.gpuToWorker();}
    head.store(head_,std::memory_order_release);
    if(mode_==Mode::threaded&&workerSleeping_.load())platform_.wakeWorker();
}
bool Queue::drawn(std::uint32_t end,std::uint32_t consumed)const{
    const auto behind=[&](std::uint32_t at){return head_>=at?head_-at:capacity_-at+head_;};
    // No more words to draw than were queued after it. (The ring never fills
    // to its last word. A lap later the second count is too small, never too
    // large.)
    return behind(consumed)<=behind(end);
}
void Queue::borrowed(const void* from,const void* to){
    const Loan loan{reinterpret_cast<std::uintptr_t>(from),reinterpret_cast<std::uintptr_t>(to),head_};
    const std::uint32_t consumed=tail.load(std::memory_order_acquire);
    for(unsigned n=0;n<loanCount_;){
        auto& known=loans_[n];
        if(known.from==loan.from&&known.to==loan.to){known.end=head_;return;}
        if(drawn(known.end,consumed))known=loans_[--loanCount_];
        else ++n;
    }
    if(loanCount_<loans_.size()){loans_[loanCount_++]=loan;return;}
    // No room: the last one stands for this one too, and for all between them.
    auto& last=loans_.back();
    last={std::min(last.from,loan.from),std::max(last.to,loan.to),head_};
}
bool Queue::borrowing(const void* from,const void* to){
    const auto first=reinterpret_cast<std::uintptr_t>(from),end=reinterpret_cast<std::uintptr_t>(to);
    if(!loanCount_)return false;
    const std::uint32_t consumed=tail.load(std::memory_order_acquire);
    for(unsigned n=0;n<loanCount_;){
        auto& loan=loans_[n];
        if(first>=loan.to||loan.from>=end)++n;
        else if(drawn(loan.end,consumed))loan=loans_[--loanCount_];
        else return true;
    }
    return false;
}
bool Queue::beginOverlap(bool always){
    if(mode_!=Mode::threaded)return false;
    if(!owned_.load(std::memory_order_relaxed)){
        if(!always)return false;
        owned_.store(true);if(platform_.gpuToWorker)platform_.gpuToWorker();
    }else if(!always&&tail.load(std::memory_order_acquire)==head_)return false;
    overlapping_.store(true,std::memory_order_relaxed);++counters_.overlaps;
    drainNotice_.store(true,std::memory_order_release);
    if(workerSleeping_.load())platform_.wakeWorker();
    return true;
}
bool Queue::consumeOne(bool worker){
    const std::uint32_t h=head.load(std::memory_order_acquire);
    if(tail_==h)return false;
    const std::uint32_t first=ring_[tail_],words=first>>8;
    const std::uint32_t* const body=ring_+tail_;
    bool sound=words>=1&&words<=capacity_-tail_;
    if(sound)switch(Kind(first&0xff)){
    case Kind::wrap:tail_=0;tail.store(0,std::memory_order_release);return true;
    case Kind::draw:{
        const std::size_t bytes=body[1];
        sound=words>=2&&even(2+(bytes+3)/4)==words;
        if(!sound)break;
        if(const char* why=runner_.draw(body+2,bytes,runner_.target()))runner_.fail(why);
        ++(worker?counters_.drawnByWorker:counters_.drawnByGame);
        break;}
    case Kind::passEnd:
        sound=words>=2;
        if(sound){if(runner_.passEnd)runner_.passEnd();++counters_.passEnds;}
        break;
    case Kind::bloom:{
        const std::size_t bytes=body[1];
        sound=words>=2&&even(2+(bytes+3)/4)==words;
        if(!sound)break;
        ++counters_.blooms;
        if(!runner_.bloom||!runner_.bloom(body+2,bytes))++counters_.bloomFailures;
        if(runner_.afterJob)runner_.afterJob();
        break;}
    case Kind::call:{
        const std::size_t bytes=body[1];
        sound=bytes<=maxCallBytes&&even(2+functionWords+(bytes+3)/4)==words;
        if(!sound)break;
        CallFunction function;std::memcpy(&function,body+2,sizeof(function));
        sound=function!=nullptr;
        if(sound){function(body+2+functionWords,bytes);++counters_.calls;if(runner_.afterJob)runner_.afterJob();}
        break;}
    default:sound=false;break;
    }
    if(!sound){
        // An unreadable record: what follows cannot be found either. Drop
        // the rest of what was published (counted; must stay zero).
        ++counters_.damaged;tail_=h;tail.store(h,std::memory_order_release);return false;
    }
    tail_+=words;tail.store(tail_,std::memory_order_release);++counters_.records;
    return true;
}
void Queue::waitForPictureWorker(unsigned budgetMicroseconds){
    if(mode_!=Mode::threaded||!platform_.now||tail.load(std::memory_order_acquire)==head_)return;
    const auto start=platform_.now();
    pictureWaiting_.store(true,std::memory_order_release);
    if(workerSleeping_.load())platform_.wakeWorker();
    while(tail.load(std::memory_order_acquire)!=head_&&platform_.now()-start<budgetMicroseconds)platform_.waitForWorker(1000);
    pictureWaiting_.store(false,std::memory_order_release);
    counters_.waitMicros+=platform_.now()-start;
}
void Queue::drain(SyncCause cause,std::size_t room){
    ++counters_.syncs;++counters_.syncsBy[unsigned(cause)];
    const std::uint64_t began=platform_.now?platform_.now():0;
    const bool ending=overlapping_.load(std::memory_order_relaxed)&&!room;
    if(ending&&cause==SyncCause::frameEnd&&tail.load(std::memory_order_acquire)==head_)++counters_.overlapsFinished;
    if(mode_==Mode::threaded){
        // The worker may be inside Platform::drained (it holds the GPU there).
        gameWants_.store(true,std::memory_order_release);
        drainNotice_.store(false);
        while(drainedBusy_.load())platform_.waitForWorker(200);
        gameWants_.store(false,std::memory_order_relaxed);
        if(tail.load(std::memory_order_acquire)!=head_){
            // Park the worker between two records; it acknowledges with
            // `parked` (release), after which its writes are visible here.
            park_.store(parkAsked);
            if(workerSleeping_.load())platform_.wakeWorker();
            bool slept=false,urgent=false;std::uint64_t waitBegan=0;
            for(unsigned spins=0;spins<parkSpinRounds&&park_.load(std::memory_order_relaxed)!=parked;++spins){}
            while(park_.load(std::memory_order_acquire)!=parked){
                if(!urgent&&platform_.workerUrgent){platform_.workerUrgent(true);urgent=true;}
                gameWaiting_.store(true);
                if(park_.load()!=parked){platform_.waitForWorker(1000);slept=true;}
                gameWaiting_.store(false);
                if(platform_.now&&platform_.workerStuck){
                    const auto now=platform_.now();
                    if(!waitBegan)waitBegan=now;
                    else if(now-waitBegan>stuckMicroseconds)platform_.workerStuck();
                }
            }
            if(slept)++counters_.parkWaits;
            if(urgent)platform_.workerUrgent(false);
        }
    }
    if(platform_.gpuToGame)platform_.gpuToGame();
    const std::uint64_t parkedAt=platform_.now?platform_.now():0;
    if(tail.load(std::memory_order_acquire)!=head_){
        ++counters_.takeovers;++counters_.takeoversBy[unsigned(cause)];
        Consuming scope(consumer_);
        if(room){
            ++counters_.partialDrains;
            while(!roomFor(room)&&consumeOne(false)){}
        }else while(consumeOne(false)){}
    }
    if(platform_.now){counters_.waitMicros+=parkedAt-began;counters_.takeoverMicros+=platform_.now()-parkedAt;}
    if(room&&tail.load()!=head_){
        // A partial drain: the worker goes on with what is left.
        if(platform_.gpuToWorker)platform_.gpuToWorker();
        park_.store(running);
        return;
    }
    overlapping_.store(false,std::memory_order_relaxed);drainNotice_.store(false,std::memory_order_relaxed);
    owned_.store(false);loanCount_=0;
    if(mode_==Mode::threaded)park_.store(running);
}
void Queue::run(){
    consumer_=true;
    while(!stopping_.load(std::memory_order_acquire)){
        std::uint32_t asked=parkAsked;
        if(park_.load()!=running){
            // Parked: the game thread consumes (it advances tail_ itself;
            // its park_ store of `running` publishes that to this thread).
            if(park_.compare_exchange_strong(asked,parked)&&gameWaiting_.load())platform_.workerProgress();
            bool back=false;
            for(unsigned n=0;!back&&n<spinRounds;++n)
                back=park_.load(std::memory_order_relaxed)!=parked||stopping_.load(std::memory_order_relaxed);
            if(back)continue;
            workerSleeping_.store(true);
            if(park_.load()!=running&&!stopping_.load())platform_.workerIdle(2000);
            workerSleeping_.store(false);
            continue;
        }
        if(consumeOne(true))continue;
        if(drainNotice_.load(std::memory_order_relaxed)){
            drainedBusy_.store(true);
            if(drainNotice_.exchange(false)&&platform_.drained)platform_.drained();
            drainedBusy_.store(false);
            continue;
        }
        if(pictureWaiting_.exchange(false,std::memory_order_acq_rel))platform_.workerProgress();
        bool more=false;
        for(unsigned n=0;!more&&n<spinRounds;++n)
            more=head.load(std::memory_order_relaxed)!=tail_||park_.load(std::memory_order_relaxed)!=running||stopping_.load(std::memory_order_relaxed)||
                 drainNotice_.load(std::memory_order_relaxed)||pictureWaiting_.load(std::memory_order_relaxed);
        if(more)continue;
        workerSleeping_.store(true);
        if(head.load()==tail_&&park_.load()==running&&!stopping_.load()&&!drainNotice_.load()&&!pictureWaiting_.load())platform_.workerIdle(2000);
        workerSleeping_.store(false);
    }
}
void Queue::stop(){
    stopping_.store(true);
    if(mode_==Mode::threaded)platform_.wakeWorker();
}
}
