#pragma once
#include <cstdint>

// Called on the loader's stack, before newlib has a heap. No allocations,
// logging, locks or static constructors are available here.
namespace dusk::native::boot {
struct Heaps {
    std::uint32_t app, linear;
    constexpr std::uint64_t bytes() const { return std::uint64_t(app) + linear; }
};
constexpr Heaps notice{12u << 20, 6u << 20};
enum class Result { game, lowLimit, queryFailed, allocationFailed, noConsole };
struct Report {
    Result result;
    std::uint32_t limit, available;
};

extern Report startup;

template<class System>
Report reserve(System& os, Heaps requested) {
    Report report{Result::queryFailed,0,0};
    // A short-lived charge during handover can clear. Re-read the
    // process quota before falling back, never underflow on a bad reply.
    for (int pass=0; pass<3; ++pass) {
        if (pass) os.wait();
        std::int64_t total=0, used=0;
        if (!os.query(total,used) || total<=0 || total>UINT32_MAX || used<0 || used>total) continue;
        report.limit=std::uint32_t(total);
        report.available=std::uint32_t(total-used) & ~0xfffu;
        report.result=Result::lowLimit;
        if (requested.bytes() > report.available) continue;
        if (os.allocate(requested)) {
            report.result=Result::game;
            return report;
        }
        report.result=Result::allocationFailed;
        break;
    }
    // Only the launcher can run on the small pair. Never run the game
    // under its normal budget by silently shrinking either pool.
    if ((report.limit && report.available<notice.bytes()) || !os.allocate(notice))
        report.result=Result::noConsole;
    return report;
}
}
