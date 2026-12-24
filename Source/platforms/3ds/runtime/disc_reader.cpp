#include "disc.hpp"
#include "primitives.hpp"
#include "thread_backend.hpp"
extern "C" void OSReport(const char*, ...);

// The threads that load the sounds and, once the music plays, every archive of
// the game (JASTaskThread, JKRAram, JKRDecomp) run on the game's core above the
// game. A read cost the GameCube's processor nothing; out of data.twilight it
// costs sums and LZ4, 4 ms with every 25 of the card while an archive loads
// (I-LOAD-2). They hand that to this thread on the second core and sleep until
// their bytes are there: the order of the loads, and all code of the game, stay
// where they are.
namespace dusk::native {
namespace {
// Below the draw worker (0x27), above the readers of models (0x2c, 0x2e) and
// the game's DVD thread (0x2d): somebody waits for what is read here.
constexpr int priority = 0x2b;
struct Job {
    std::uint32_t file, offset;
    void* output;
    std::size_t size;
    data::ReadCost& cost;
    bool right, done;
};
std::int32_t turn;     // Held by the one who asks, until it has its bytes.
std::int32_t state;    // `job` and what is in it.
std::int32_t asked;    // Only the reader sleeps on it, and only the one who asks on the other (I-THR-25).
std::int32_t answered;
Job* job{};
int gameCore{};

void serve(void*) {
    lock(&state);
    for (;;) {
        while (!job || job->done) conditionWait(&asked, &state);
        auto& mine = *job;
        unlock(&state);
        mine.right = data::read(mine.file, mine.offset, mine.output, mine.size, mine.cost);
        lock(&state);
        mine.done = true;
        conditionBroadcast(&answered);
    }
}
DiscReadElsewhere handOver(std::uint32_t file, std::uint32_t offset, void* output, std::size_t size, data::ReadCost& cost) {
    // The game itself has nothing to do meanwhile, and a thread of another core is in nobody's way.
    if (platformIsMainThread() || platformCurrentCore() != gameCore) return {};
    Job mine{file, offset, output, size, cost, false, false};
    lock(&turn);
    lock(&state);
    job = &mine;
    conditionBroadcast(&asked);
    while (!mine.done) conditionWait(&answered, &state);
    job = nullptr;
    unlock(&state);
    unlock(&turn);
    return {true, mine.right};
}
}
void startDiscReader() {
    if (discReadElsewhere.load(std::memory_order_relaxed)) return;
    lockInit(&turn); lockInit(&state);
    conditionInit(&asked); conditionInit(&answered);
    gameCore = platformCurrentCore();
    // Never stopped: nobody asks once the loaders have ended.
    const bool made = bool(platformCreateThread(serve, nullptr, 32 * 1024, priority, 2));
#if defined(DUSK_GAME_DIAGNOSTICS)
    // Its A/B, one build: same thread, same memory, nobody asks it.
    if (!discReaderUsed) return OSReport("Native loader: the loaders of the game's core unpack there (disc-reader.txt)\n");
#endif
    OSReport(made ? "Native loader: core 2 unpacks for the loaders of the game's core, priority %02x\n"
                  : "Native loader: core 2 refused a thread at %02x, the loaders of the game's core unpack there\n", unsigned(priority));
    if (made) discReadElsewhere.store(handOver, std::memory_order_release);
}
}
