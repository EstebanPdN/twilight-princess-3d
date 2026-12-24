// Host test of runtime/disc_reader.cpp: which thread asks the card and unpacks
// for whom, that a loader's commands end in their order with the right bytes,
// and that nobody is forgotten when the card fails or two loaders ask at once.
#include "../runtime/disc.hpp"
#include "../runtime/primitives.hpp"
#include "../runtime/thread_backend.hpp"
#include "data_fixture.hpp"
#include <atomic>
#include <cstdarg>
#include <mutex>
#include <random>
#include <thread>

using namespace dusk::native;
using namespace fixture;
namespace {
std::string said;
const auto game = std::this_thread::get_id();
thread_local int core = 0;
bool refuse{};
int wantedPriority{}, wantedCore{};
std::atomic<std::thread::id> reader{};

// Who has asked the card since the last look.
std::mutex askersLock;
std::vector<std::thread::id> askers;
std::atomic<unsigned> slow{}; // microseconds of a request
void asked() {
    { std::lock_guard hold(askersLock); if (std::ranges::find(askers, std::this_thread::get_id()) == askers.end()) askers.push_back(std::this_thread::get_id()); }
    if (const auto wait = slow.load()) std::this_thread::sleep_for(std::chrono::microseconds(wait));
}
std::vector<std::thread::id> askedSince() { std::lock_guard hold(askersLock); return std::exchange(askers, {}); }

struct Contents { DataFile file; std::vector<std::pair<std::uint32_t, Bytes>> entries; };
Contents contents() {
    Contents c;
    std::mt19937 random(5);
    for (unsigned n = 0; n < 24; ++n) {
        const bool plain = n % 4 == 3; // the sound's files
        Bytes bytes(1 + random() % (n % 6 == 0 ? 900'000 : 90'000));
        unsigned char value = 0;
        for (auto& b : bytes) b = plain ? static_cast<unsigned char>(random()) : random() % 9 ? value : value = static_cast<unsigned char>(random());
        const auto entry = c.file.file("file" + std::to_string(n), bytes, plain);
        c.entries.emplace_back(entry, std::move(bytes));
    }
    return c;
}
bool right(Disc& disc, const std::pair<std::uint32_t, Bytes>& entry, std::uint32_t offset, std::size_t size) {
    DiscFile file;
    Bytes out(size + 1, 0xa5);
    assert(disc.openFile(entry.first, file) == DiscFileStatus::ready);
    if (!disc.readFile(file, offset, out.data(), size)) return false;
    assert(std::equal(out.begin(), out.end() - 1, entry.second.begin() + offset) && out.back() == 0xa5);
    return true;
}
template <class Work> std::thread on(int which, Work work) { return std::thread([=] { core = which; work(); }); }
// As JASTaskThread does: one command after another, each a header and then the whole file.
void commands(Disc& disc, const Contents& c, unsigned seed, unsigned count, std::atomic<unsigned>& done) {
    std::mt19937 random(seed);
    for (unsigned n = 0; n < count; ++n) {
        const auto& entry = c.entries[random() % c.entries.size()];
        const auto size = entry.second.size();
        assert(right(disc, entry, 0, std::min<std::size_t>(size, 32)) && right(disc, entry, 0, size));
        const auto from = random() % size;
        assert(right(disc, entry, std::uint32_t(from), 1 + random() % (size - from)));
        assert(done.fetch_add(1) == n);
    }
}
}
extern "C" void OSReport(const char* format, ...) {
    char text[256];
    va_list values;
    va_start(values, format);
    std::vsnprintf(text, sizeof text, format, values);
    va_end(values);
    said += text;
}
namespace dusk::native {
bool platformIsMainThread() { return std::this_thread::get_id() == game; }
int platformCurrentCore() { return core; }
NativeThreadHandle platformCreateThread(void (*entry)(void*), void* argument, std::size_t bytes, int priority, int which) {
    assert(bytes >= 16 * 1024);
    wantedPriority = priority; wantedCore = which;
    if (refuse) return {};
    on(which, [=] { reader = std::this_thread::get_id(); entry(argument); }).detach();
    return {&core, 0};
}
}

int main(int argc, char** argv) {
    assert(argc == 2);
    const auto path = std::string(argv[1]) + "/disc-reader-test.twilight";
    const auto c = contents();
    c.file.save(path);
    auto& card = data::testCard;
    card.asked = asked;
    Disc disc;
    std::vector<unsigned char> windows(4 * data::blockBytes);
    assert(disc.configureReadAhead(windows.data(), windows.size(), 2, 2 * data::blockBytes, data::blockBytes) && disc.open(path.c_str()) == DiscStatus::ready);
    askedSince();
    const auto& large = c.entries[0];
    const auto whole = [&](std::thread::id& who) { return [&] { who = std::this_thread::get_id(); assert(right(disc, large, 0, large.second.size())); }; };
    std::thread::id who;
    using Ids = std::vector<std::thread::id>;

    // Without a reader, and with one that core 2 refused, each reads by itself.
    on(0, whole(who)).join();
    assert(askedSince() == Ids{who});
    refuse = true;
    startDiscReader();
    assert(!discReadElsewhere.load() && said.find("refused a thread at 2b") != said.npos);
    on(0, whole(who)).join();
    assert(askedSince() == Ids{who});
    // disc-reader.txt=0, the A of the A/B.
    said.clear();
    discReaderUsed = false;
    startDiscReader();
    assert(!discReadElsewhere.load() && said == "Native loader: the loaders of the game's core unpack there (disc-reader.txt)\n");
    discReaderUsed = true;

    // With it, the loaders of the game's core ask nothing of the card. The game and the other cores do.
    refuse = false; said.clear();
    startDiscReader();
    startDiscReader(); // Only one.
    assert(discReadElsewhere.load() && wantedCore == 2 && wantedPriority == 0x2b && said == "Native loader: core 2 unpacks for the loaders of the game's core, priority 2b\n");
    on(0, whole(who)).join();
    assert(askedSince() == Ids{reader.load()} && who != reader.load());
    whole(who)();
    assert(askedSince() == Ids{game});
    for (const int other : {1, 2}) { on(other, whole(who)).join(); assert(askedSince() == Ids{who}); }

    // Two loaders of the game's core, the DVD thread of the second and the game, all at once.
    std::atomic<unsigned> done[4]{};
    std::vector<std::thread> threads;
    for (unsigned n = 0; n < 3; ++n) threads.push_back(on(n == 2 ? 2 : 0, [&, n] { commands(disc, c, n, 150, done[n]); }));
    commands(disc, c, 9, 150, done[3]);
    for (auto& t : threads) t.join();
    for (const auto& d : done) assert(d == 150);
    askedSince();

    // The card is taken out under a read. The loader gets its refusal, and the next
    // one its turn; with the card back both go on.
    slow = 300;
    std::atomic<unsigned> good{}, bad{};
    std::atomic<bool> stop{};
    for (auto& t : threads) t = on(0, [&] {
        while (!stop) {
            if (right(disc, large, 0, large.second.size())) ++good;
            else { ++bad; assert(disc.currentStatus() != DiscStatus::malformed); std::this_thread::yield(); }
        }
    });
    const auto until = [](std::atomic<unsigned>& count, unsigned more) { for (const unsigned from = count; count < from + more;) std::this_thread::yield(); };
    for (unsigned round = 0; round < 12; ++round) { until(good, 4); card.take(); until(bad, 4); card.out = false; }
    until(good, 4);
    stop = true;
    for (auto& t : threads) t.join();
    assert(askedSince() == Ids{reader.load()} && disc.currentStatus() == DiscStatus::ready);
    card.asked = nullptr;
    std::remove(path.c_str());
    std::printf("PASS disc reader: loaders of the game's core get their bytes from the second one, in their order, 600 commands of 4 threads; "
                "%u reads right and %u refused with the card taken out 12 times\n", good.load(), bad.load());
    std::fflush(stdout);
    std::_Exit(0); // The reader sleeps for ever.
}
