#pragma once
// What the game tells the loader of ready models (model_loader.hpp), for the
// original's own files. Game thread. Without a loader nothing happens, and
// every archive has arrived.
#include "game_source.hpp"
namespace dusk::pica::models {
// A resource archive comes into memory, with models or without.
void enter(const void* archive);
// It, or one that is mounted for good, has this model in it, once for each. A
// cutscene's models are made in the very tick that first draws them.
void hold(const void* archive,const SourceIdentity&,bool cutscene);
// The archives that hold `base` hold `made` too: the same model with the
// images of the stage or of a shared archive.
void holdToo(const SourceIdentity& base,const SourceIdentity& made);
void release(const void* archive); // The archive leaves memory.
// The models of the archive (null: of all archives) are here, or will not
// come: what waits for the archive can go on. Never before an archive that came
// into memory earlier. False for 2 s at the most, and never again once it was
// true, until the archive leaves.
bool arrived(const void* archive);
// While a process does one step of its creation. Archives came in the order in
// which they were asked for, and an actor may go by the last one alone
// (daObjGraRock_c::create): once one waits for its models, whatever the same
// step asks for after it waits too.
class CreationStep {
public:
    CreationStep():outer(now){now=asked;}
    ~CreationStep(){now=outer;}
    CreationStep(const CreationStep&)=delete;
    CreationStep& operator=(const CreationStep&)=delete;
private:
    friend bool arrived(const void* archive);
    enum State:std::uint8_t {none,asked,waits};
    static State now;
    const State outer; // An actor can make another one in its own step.
};
// While this lives every archive in memory has arrived: an actor that is made in
// a single step (fopAcM_fastCreate) would be given up, which is worse than a
// picture or two without its model, and an archive that is about to leave needs
// none (dStage_roomControl_c::resetArchiveBank).
class AtOnce {
public:
    AtOnce():outer(now){now=true;}
    ~AtOnce(){now=outer;}
    AtOnce(const AtOnce&)=delete;
    AtOnce& operator=(const AtOnce&)=delete;
private:
    friend bool arrived(const void* archive);
    static bool now;
    const bool outer;
};
unsigned readSoFar(); // Models, since the start: who waits for some sees that it goes on.
}
