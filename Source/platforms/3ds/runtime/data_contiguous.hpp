#pragma once
// data.twilight in one run on the card. A request far from the last one takes
// 2 ms there, and 90 to 370 ms in a file of many pieces (New 3DS):
// every load of the game would wait for the card. A computer leaves it so on a
// card whose free room is scattered. The game then makes one copy of it, once.
#include <cstdint>
#if !defined(__3DS__)
#include <functional>
#include <string>
#include <vector>
#endif

namespace dusk::native::data {
enum class Layout : std::uint8_t {
    oneRun, // Nothing to do.
    copied, // It was in pieces.
    // It is in pieces, and stays so:
    kept,   // the player did not want to wait, or no copy was better before,
    noRoom, // the card has no room for a second one,
    noRun,  // or only in pieces too,
    failed, // or it does not take the copy.
    closed  // The player left the game meanwhile.
};
enum class Answer : std::uint8_t { goOn, skip, close };
// Several times a second while it copies and checks.
using Page = Answer (*)(unsigned percent);
// After open(), before anything else reads. Whatever moment the power goes, the
// next open() finds a whole file. `always`: also when it is in one run already.
Layout makeContiguous(Page, bool always = false);
// Whether it lies in one run; says so in the log.
bool contiguous();

#if defined(__3DS__)
// The same with its page on the lower screen. False: the player left the game.
bool prepareData();
#else
// The card of the tests.
struct TestCopy {
    std::uint64_t clock{}, room = ~0ull; // Microseconds, and the bytes free.
    std::function<bool(const char* name)> pieces; // Whether that file is in pieces.
    std::function<void(const char* what)> asked;  // Before each change of the card, and in the middle of one ("half ...").
    std::function<bool(const char* what)> refuses;
    std::vector<std::string> log;
};
inline TestCopy testCopy;
#endif
}
