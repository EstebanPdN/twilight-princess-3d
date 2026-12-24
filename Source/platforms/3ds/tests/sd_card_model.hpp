#pragma once
// An SD card in memory that behaves like the 3DS one, for tests of code that writes files with the C
// library: a rename does not replace a file, unflushed data is lost, a power cut in a call leaves half
// of its work, either half, and a full card takes no new cluster. Every call can be made to fail.
// Include it after the other headers and before the code under test, which then reads and writes here.
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace {
using Bytes = std::vector<unsigned char>;
enum class Fault { error, doneButError, dropped, powerCut, tornLess, tornMore, glitch, hidden, dead, gone };
constexpr Fault everyFault[] = {Fault::error, Fault::doneButError, Fault::dropped, Fault::powerCut, Fault::tornLess,
    Fault::tornMore, Fault::glitch, Fault::hidden, Fault::dead, Fault::gone};
const char* faultName(Fault fault) {
    static constexpr const char* names[] = {"fails", "is done but reports an error", "reports success but writes nothing",
        "power cut before it", "power cut in it, less is left", "power cut in it, more is left",
        "fails with the next calls", "finds no file, as the next calls", "fails with every call after it",
        "finds no file, as every call after it"};
    return names[int(fault)];
}
// The card says that there is no file, as when it was taken out.
bool hides(Fault fault) { return fault == Fault::hidden || fault == Fault::gone; }
struct PowerCut {};

// A name leads to a chain of clusters. A rename that was cut short can leave two names on one chain,
// and a removal a name on a free one. The next new file takes the free clusters: the names still on
// them then read that file. Until then the card may refuse them, or read and write them as if
// nothing was wrong (usesFree).
struct Chain { Bytes bytes; bool freed = false; unsigned clusters = 0; };
using Files = std::map<std::string, Bytes>;
std::map<std::string, std::shared_ptr<Chain>> card;
bool usesFree;
constexpr unsigned clusterSize = 32768;
unsigned freeClusters = ~0u;          // of the whole card
unsigned folders = 3;                 // of the three the save is in
unsigned calls;                       // SD calls since the scenario began
struct Planned { unsigned at; Fault kind; unsigned next = 5; } faults[2]; // next: calls that a glitch takes with it
unsigned deaf;                        // the card answers nothing up to this call
int deafCode = EIO;                   // what it says instead
unsigned troubled;                    // the last call that went wrong
std::string trace;
bool tracing;

struct Write { std::size_t at; Bytes bytes; };
struct Handle { std::string name; std::size_t at; std::vector<Write> unflushed; bool failed; };
std::vector<std::unique_ptr<Handle>> handles;

// Counts the call and says how it goes. nullptr: normally.
const Fault* arrive(const char* call, const std::string& name) {
    ++calls;
    if (tracing) trace += "  " + std::to_string(calls) + " " + call + " " + name.substr(name.rfind('/') + 1) + "\n";
    if (calls <= deaf) { static constexpr Fault error = Fault::error; troubled = calls; return &error; }
    deafCode = EIO;
    for (auto& fault : faults) if (fault.at == calls) {
        if (fault.kind == Fault::dropped && std::strcmp(call, "write") != 0) return nullptr;
        const bool passes = fault.kind == Fault::glitch || fault.kind == Fault::hidden;
        if (tracing) trace += std::string("    ^ ") + faultName(fault.kind) + (passes ? ", " + std::to_string(fault.next) : "") + "\n";
        troubled = calls;
        if (fault.kind == Fault::powerCut) throw PowerCut{};
        if (passes) deaf = calls + fault.next;
        if (fault.kind == Fault::dead || fault.kind == Fault::gone) deaf = ~0u;
        if (hides(fault.kind)) deafCode = ENOENT;
        return &fault.kind;
    }
    return nullptr;
}
bool torn(const Fault* fault) { return fault && (*fault == Fault::tornLess || *fault == Fault::tornMore); }
bool refused(const Fault* fault) {
    return fault && (*fault == Fault::error || *fault == Fault::glitch || *fault == Fault::dead || hides(*fault));
}
int fail(int code) { errno = code; return -1; }
void release(Chain& chain) {
    if (freeClusters != ~0u) freeClusters += std::exchange(chain.clusters, 0);
    chain.freed = !chain.bytes.empty(); // an empty file has none to lose
}
// Room for this many bytes of the file, or the answer of a full card.
bool grow(Chain& chain, std::size_t bytes) {
    const auto wanted = unsigned((bytes + clusterSize - 1) / clusterSize);
    if (freeClusters == ~0u || wanted <= chain.clusters) return true;
    if (wanted - chain.clusters > freeClusters) { errno = ENOSPC; return false; }
    freeClusters -= wanted - chain.clusters;
    chain.clusters = wanted;
    return true;
}
Handle& handle(std::FILE* file) { return *reinterpret_cast<Handle*>(file); }

std::FILE* sdOpen(const char* name, const char* mode) {
    const bool create = mode[0] != 'r';
    const auto* fault = arrive(create ? "create" : "open", name);
    if (refused(fault)) { errno = deafCode; return nullptr; }
    const auto found = card.find(name);
    if ((std::strstr(name, "/Card A/") && folders < 3) || (!create && found == card.end())) { errno = ENOENT; return nullptr; }
    if (mode[0] == 'w' || found == card.end()) { // "a" leaves a file as it is
        if (found != card.end()) release(*found->second);
        if (fault && *fault == Fault::tornMore) throw PowerCut{}; // free clusters, the old entry
        card[name] = std::make_shared<Chain>();
    }
    if (torn(fault)) throw PowerCut{};
    if (fault) { errno = EIO; return nullptr; }
    handles.push_back(std::make_unique<Handle>(Handle{name, 0, {}, false}));
    return reinterpret_cast<std::FILE*>(handles.back().get());
}
int sdBuffer(std::FILE*, char*, int, std::size_t) { return 0; }
std::size_t sdRead(void* out, std::size_t size, std::size_t count, std::FILE* file) {
    auto& h = handle(file);
    const auto* fault = arrive("read", h.name);
    if (torn(fault)) throw PowerCut{};
    const auto& chain = *card.at(h.name);
    if (fault || (chain.freed && !usesFree)) { h.failed = true; errno = EIO; return 0; }
    const auto got = std::min(size * count, chain.bytes.size() - std::min(h.at, chain.bytes.size()));
    if (got) std::memcpy(out, chain.bytes.data() + h.at, got);
    h.at += got;
    return got / size;
}
// Data that reaches the card. What a power cut leaves out is the old data, or garbage past its end.
bool flush(Handle& h, const Fault* fault = nullptr) {
    for (const auto& [at, bytes] : std::exchange(h.unflushed, {})) {
        auto& chain = card.at(h.name);
        if (chain->freed && !usesFree) return false;
        if (chain->bytes.empty())
            for (const auto& [other, old] : card) if (old->freed) { *old = {}; chain = old; break; }
        const bool less = fault && *fault == Fault::tornLess, more = fault && *fault == Fault::tornMore;
        const auto first = more ? bytes.size() / 2 : 0, last = less ? bytes.size() / 2 : bytes.size();
        if (chain->bytes.size() < at + last) chain->bytes.resize(at + last, 0xee);
        std::copy(bytes.begin() + long(first), bytes.begin() + long(last), chain->bytes.begin() + long(at + first));
    }
    if (torn(fault)) throw PowerCut{};
    return true;
}
std::size_t sdWrite(const void* data, std::size_t size, std::size_t count, std::FILE* file) {
    auto& h = handle(file);
    const auto* fault = arrive("write", h.name);
    if (refused(fault)) { h.failed = true; errno = deafCode; return 0; }
    if (!grow(*card.at(h.name), h.at + size * count)) { h.failed = true; return 0; }
    if (fault && *fault == Fault::dropped) return count;
    const auto* bytes = static_cast<const unsigned char*>(data);
    h.unflushed.push_back({h.at, Bytes(bytes, bytes + size * count)});
    h.at += size * count;
    if (torn(fault)) flush(h, fault);
    if (fault) { h.failed = true; errno = EIO; return 0; }
    return count;
}
int sdNumber(std::FILE* file) {
    for (std::size_t at = 0; at < handles.size(); ++at) if (handles[at].get() == &handle(file)) return int(at);
    return -1;
}
int sdFlush(int number) {
    auto& h = *handles.at(std::size_t(number));
    const auto* fault = arrive("flush", h.name);
    if (refused(fault)) return fail(deafCode);
    return !flush(h, fault) || fault ? fail(EIO) : 0;
}
int sdClose(std::FILE* file) {
    auto& h = handle(file);
    const auto* fault = arrive("close", h.name);
    if (torn(fault)) throw PowerCut{};
    if (refused(fault)) return fail(deafCode); // what was not flushed is lost
    return !flush(h) || fault ? fail(EIO) : 0;
}
int sdError(std::FILE* file) { return handle(file).failed; }
int sdSeek(std::FILE* file, long to, int from) {
    auto& h = handle(file);
    h.at = std::size_t(to) + (from == SEEK_END ? card.at(h.name)->bytes.size() : 0);
    return 0;
}
long sdTell(std::FILE* file) { return long(handle(file).at); }
int sdRemove(const char* name) {
    const auto* fault = arrive("remove", name);
    if (refused(fault)) return fail(deafCode);
    const auto found = card.find(name);
    if (found == card.end()) { if (torn(fault)) throw PowerCut{}; return fail(ENOENT); }
    release(*found->second);
    if (!fault || *fault != Fault::tornMore) card.erase(found);
    if (torn(fault)) throw PowerCut{};
    return fault ? fail(EIO) : 0;
}
int sdRename(const char* from, const char* to) {
    const auto* fault = arrive("rename", std::string(from) + " to " + (std::strrchr(to, '/') + 1));
    if (refused(fault)) return fail(deafCode);
    if (!card.contains(from)) return fail(ENOENT);
    if (card.contains(to)) return fail(EEXIST);
    const auto chain = card[from];
    if (!fault || *fault != Fault::tornMore) card.erase(from);
    if (!fault || *fault != Fault::tornLess) card[to] = chain;
    if (torn(fault)) throw PowerCut{};
    return fault ? fail(EIO) : 0;
}
// The outer folder is made first.
int sdDirectory(const char* name, int) {
    const auto* fault = arrive("mkdir", name);
    if (torn(fault)) throw PowerCut{};
    if (fault) return fail(refused(fault) ? deafCode : EIO);
    const unsigned number = std::strstr(name, "/Card A") ? 3 : std::strstr(name, "/USA") ? 2 : 1;
    if (number <= folders) return fail(EEXIST);
    if (number > folders + 1) return fail(ENOENT);
    if (!freeClusters) return fail(ENOSPC);
    if (freeClusters != ~0u) --freeClusters;
    folders = number;
    return 0;
}
struct sdSpace { unsigned long f_bfree, f_frsize; };
int sdSpace(const char* name, struct sdSpace* out) {
    const auto* fault = arrive("space", name);
    if (torn(fault)) throw PowerCut{};
    if (fault) return fail(refused(fault) ? deafCode : EIO);
    *out = {freeClusters, clusterSize};
    return 0;
}
int sdPause(unsigned) { return 0; }
}
namespace std {
using ::sdOpen; using ::sdBuffer; using ::sdRead; using ::sdWrite; using ::sdClose; using ::sdError;
using ::sdSeek; using ::sdTell; using ::sdRemove; using ::sdRename;
}
#undef fileno
#undef ferror
#define fopen sdOpen
#define setvbuf sdBuffer
#define fread sdRead
#define fwrite sdWrite
#define fileno sdNumber
#define fsync sdFlush
#define fclose sdClose
#define ferror sdError
#define fseek sdSeek
#define ftell sdTell
#define remove sdRemove
#define rename sdRename
#define mkdir sdDirectory
#define usleep sdPause
#define statvfs sdSpace
