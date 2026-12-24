#include "dvd_provider.hpp"
#include "bootstrap.hpp"
#include "thread_backend.hpp"
#include "tour_load_cost.hpp"
#include <dolphin/dvd.h>
#include <dolphin/os.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#if defined(__3DS__)
#include <3ds.h>
#include <malloc.h>
#endif

namespace {
std::atomic_flag providerClaim = ATOMIC_FLAG_INIT;
thread_local dusk::native::DvdProvider* activeProvider = nullptr;
std::atomic<dusk::native::DvdProvider*> sharedProvider{};
// Covers handles, names and directory cursors, always briefly. A read holds
// no lock: a sound stream is served while an archive loads.
struct RegistryAccess {
    OSMutex* mutex{};
    RegistryAccess([[maybe_unused]] const char* operation=__builtin_FUNCTION()){
        if(!sharedProvider.load(std::memory_order_acquire))return;
        struct Registry {OSMutex value;Registry(){OSInitMutex(&value);}};
        static Registry registry;
        mutex=&registry.value;
#if defined(__3DS__)
        const auto start=dusk::native::tourGameLoadStart();
#endif
        OSLockMutex(mutex);
#if defined(__3DS__)
        dusk::native::finishTourDvdLock(start,operation);
#endif
    }
    ~RegistryAccess(){if(mutex)OSUnlockMutex(mutex);}
};
dusk::native::DvdProvider* currentProvider(){auto* shared=sharedProvider.load(std::memory_order_acquire);return shared?shared:activeProvider;}
std::atomic<s32> driveStatus{DVD_STATE_NO_DISK};
void publishDrive(dusk::native::DiscStatus status){
    using dusk::native::DiscStatus;
    const s32 state=status==DiscStatus::ready?DVD_STATE_END:
                    status==DiscStatus::missing?DVD_STATE_NO_DISK:
                    status==DiscStatus::unsupported?DVD_STATE_WRONG_DISK:DVD_STATE_FATAL_ERROR;
    driveStatus.store(state,std::memory_order_release);
}
#if defined(__3DS__)
// Who reads the disc: the game code that asked (the return address of the DVD
// call) on the thread it ran on, per report interval. Any thread counts; the
// game thread's report takes the counts with exchanges.
constexpr unsigned readerSlots=24,readSizeClasses=7; // <=64 B, <=1 KiB, <=8 KiB, <=16 KiB, <=32 KiB, <=128 KiB, larger
struct Reader {
    std::atomic<std::uintptr_t> caller{},thread{};
    std::atomic<std::uint32_t> reads{},bytes{},sequential{},sourceCalls{};
    std::atomic<std::uint32_t> sizes[readSizeClasses]{};
};
Reader readers[readerSlots];
unsigned readSizeClass(std::uint32_t n){return n<=64?0:n<=1024?1:n<=8192?2:n<=16384?3:n<=32768?4:n<=131072?5:6;}
void noteReader(const void* caller,std::uint32_t bytes,bool sequential,std::uint32_t sourceCalls){
    const auto key=caller?reinterpret_cast<std::uintptr_t>(caller):std::uintptr_t(1);
    const auto thread=reinterpret_cast<std::uintptr_t>(OSGetCurrentThread());
    Reader* slot=&readers[readerSlots-1]; // whatever finds no slot of its own
    for(unsigned i=0;i+1<readerSlots;++i){
        auto owner=readers[i].thread.load(std::memory_order_relaxed);
        if(!owner&&readers[i].thread.compare_exchange_strong(owner,thread,std::memory_order_relaxed)){
            readers[i].caller.store(key,std::memory_order_release);slot=&readers[i];break;
        }
        if(owner==thread&&readers[i].caller.load(std::memory_order_relaxed)==key){slot=&readers[i];break;}
    }
    slot->reads.fetch_add(1,std::memory_order_relaxed);slot->bytes.fetch_add(bytes,std::memory_order_relaxed);
    if(sequential)slot->sequential.fetch_add(1,std::memory_order_relaxed);
    slot->sourceCalls.fetch_add(sourceCalls,std::memory_order_relaxed);
    slot->sizes[readSizeClass(bytes)].fetch_add(1,std::memory_order_relaxed);
}
#endif
}
namespace dusk::native {
DvdProvider::DvdProvider(Disc& input) : disc(input) {
    if(disc.currentStatus()!=DiscStatus::ready)return;
    if (activeProvider || providerClaim.test_and_set(std::memory_order_acquire)) return;
    if (!found(disc.findDirectory("/", currentDirectory))) {
        providerClaim.clear(std::memory_order_release); return;
    }
    currentPath[0] = '/';
    owner = OSGetCurrentThread(); activeProvider = this; result = DvdStatus::ready;
    disc.observeState(publishDrive);
}
bool DvdProvider::bound() const { return owner && ((owner == OSGetCurrentThread() && activeProvider == this)||sharedProvider.load(std::memory_order_acquire)==this); }
bool DvdProvider::shareWithGameWorkers(){if(!bound())return false;dusk::native::DvdProvider* empty=nullptr;return sharedProvider.compare_exchange_strong(empty,this,std::memory_order_release);}
bool DvdProvider::found(DiscFileStatus status) {
    result = status == DiscFileStatus::ready ? DvdStatus::ready :
             status == DiscFileStatus::notFound ? DvdStatus::notFound :
             status == DiscFileStatus::invalidPath ? DvdStatus::invalidArgument : DvdStatus::ioError;
    return status == DiscFileStatus::ready;
}
bool DvdProvider::absolutePath(const char* path, std::array<char, 1024>& output, bool directory) {
    output.fill(0); result = DvdStatus::invalidArgument;
    if (!path) return false;
    std::size_t size = 0;
    while (size < output.size() && path[size]) ++size;
    if (!size || size == output.size()) return false;
    if (directory && size > 1 && path[size - 1] == '/') {
        if (path[size - 2] == '/') return false;
        --size;
    }
    std::size_t prefix = 0;
    if (path[0] != '/') {
        RegistryAccess access;
        if (!disc.directoryValid(currentDirectory)) { result = DvdStatus::ioError; return false; }
        prefix = std::strlen(currentPath.data());
        std::memcpy(output.data(), currentPath.data(), prefix);
        if (prefix > 1) output[prefix++] = '/';
    }
    if (size >= output.size() - prefix) return false;
    std::memcpy(output.data() + prefix, path, size);
    return true;
}
DvdProvider::~DvdProvider() {
    if (!owner) return;
    if (!bound()) fatal("DVD provider destroyed outside its loading worker\n");
    // Do not dereference caller-owned records during teardown; every outstanding
    // record becomes invalid because the scope-local registry disappears.
    auto* shared=this;
    sharedProvider.compare_exchange_strong(shared,nullptr,std::memory_order_acq_rel);
    disc.observeState(nullptr);driveStatus.store(DVD_STATE_NO_DISK,std::memory_order_release);
    activeProvider = nullptr; owner = nullptr; providerClaim.clear(std::memory_order_release);
}
bool DvdProvider::open(const char* path, DVDFileInfo* info) {
    RegistryAccess access;
    if (!bound()) return false;
    result = DvdStatus::invalidArgument;
    if (!path || !info) return false;
    for (const auto& slot : slots) if (slot.info == info) return false;
    std::array<char, 1024> resolved{};
    if (!absolutePath(path, resolved, false)) return false;
    DiscFile file;
    if (!found(disc.findFile(resolved.data(), file))) return false;
    if (file.size() > std::numeric_limits<std::int32_t>::max()) { result = DvdStatus::unsupported; return false; }
    auto slot = std::find_if(slots.begin(), slots.end(), [](const auto& value) { return !value.info; });
    if (slot == slots.end()) {
        result = DvdStatus::exhausted;
        OSReport("Native DVD open exhausted: %u retained file records\n",fileCapacity);
        return false;
    }
    slot->file = file; slot->info = info;
    std::strcpy(slot->path.data(), resolved.data());
    *info = {}; info->length = file.size(); info->startAddr=file.entryIndex(); info->cb.state = DVD_STATE_END;
    result = DvdStatus::ready;
    return true;
}
bool DvdProvider::close(DVDFileInfo* info) {
    if (!bound()) return false;
    result = DvdStatus::invalidArgument;
    if (!info) return false;
    for (;; platformThreadSleep(1'000'000)) {
        RegistryAccess access;
        const auto slot = std::find_if(slots.begin(), slots.end(), [info](const Slot& value) { return value.info == info; });
        if (slot == slots.end()) return false;
        if (slot->reading) continue;
        slot->info = nullptr; *info = {}; info->cb.state = DVD_STATE_END;
        result = DvdStatus::ready; return true;
    }
}
bool DvdProvider::settle(const DVDCommandBlock* block) const {
    for (;; platformThreadSleep(1'000'000)) {
        RegistryAccess access;
        const auto slot = std::find_if(slots.begin(), slots.end(), [block](const Slot& value) { return value.info && &value.info->cb == block; });
        if (slot == slots.end()) return false;
        if (!slot->reading) return true;
    }
}
bool DvdProvider::openEntry(std::int32_t entry,DVDFileInfo* info) {
    RegistryAccess access;
    if(!bound())return false;
    result=DvdStatus::invalidArgument;
    if(entry<0 || !info)return false;
    for(const auto& slot:slots)if(slot.info==info)return false;
    DiscFile file;
    const auto found=disc.openFile(static_cast<std::uint32_t>(entry),file);
    if(found!=DiscFileStatus::ready) {
        result=found==DiscFileStatus::notFound?DvdStatus::notFound:DvdStatus::ioError;
        return false;
    }
    if(file.size()>INT32_MAX){result=DvdStatus::unsupported;return false;}
    auto slot=std::find_if(slots.begin(),slots.end(),[](const auto& value){return !value.info;});
    if(slot==slots.end()){
        result=DvdStatus::exhausted;
        OSReport("Native DVD entry %ld exhausted: %u retained file records\n",static_cast<long>(entry),fileCapacity);
        return false;
    }
    slot->file=file;slot->info=info;slot->path.fill(0);
    *info={};info->length=file.size();info->startAddr=file.entryIndex();info->cb.state=DVD_STATE_END;
    result=DvdStatus::ready;return true;
}
std::int32_t DvdProvider::fileStatus(const DVDFileInfo* info) const {
    return info ? commandStatus(&info->cb) : DVD_STATE_FATAL_ERROR;
}
std::int32_t DvdProvider::commandStatus(const DVDCommandBlock* block) const {
    RegistryAccess access;
    if (!bound() || !block) return DVD_STATE_FATAL_ERROR;
    for (const auto& slot : slots) {
        if (slot.info && &slot.info->cb == block && disc.readFile(slot.file, 0, nullptr, 0))
            return block->state;
    }
    return DVD_STATE_FATAL_ERROR;
}
std::int32_t DvdProvider::read(DVDFileInfo* info, void* output, std::int32_t length, std::int32_t offset,
                               [[maybe_unused]] const void* caller) {
    if (!bound()) return DVD_RESULT_FATAL_ERROR;
    result = DvdStatus::invalidArgument;
    if (!info || length < 0 || offset < 0 || (length && !output)) return DVD_RESULT_FATAL_ERROR;
    DiscFile file;
    std::uint32_t count;
    [[maybe_unused]] bool sequential;
    {
        RegistryAccess access;
        const auto slot = std::find_if(slots.begin(), slots.end(),
            [info](const Slot& value) { return value.info == info; });
        if (slot == slots.end()) return DVD_RESULT_FATAL_ERROR;
        file = slot->file;
        if (std::uint32_t(offset) > file.size()) return DVD_RESULT_FATAL_ERROR;
        count = std::min(std::uint32_t(length), file.size() - std::uint32_t(offset));
        sequential = slot->nextOffset == std::uint32_t(offset);
        slot->nextOffset = std::uint32_t(offset) + count;
        ++slot->reading;
        info->cb.state = DVD_STATE_BUSY;
        info->cb.command=DVD_COMMAND_READ;
        info->cb.offset = offset; info->cb.length = length; info->cb.addr = output;
        info->cb.currTransferSize = info->cb.transferredSize = 0;
    }
    [[maybe_unused]] const auto sourceBefore = disc.sourceReads();
    const bool success = disc.readFile(file, offset, output, count);
#if defined(__3DS__)
    // Two threads reading at once may count each other's requests.
    if (success && count) noteReader(caller, count, sequential, disc.sourceReads() - sourceBefore);
#endif
    RegistryAccess completed;
    --std::find_if(slots.begin(), slots.end(), [info](const Slot& value) { return value.info == info; })->reading;
    if (!success) {
        info->cb.state = DVD_STATE_FATAL_ERROR; result = DvdStatus::ioError;
        return DVD_RESULT_FATAL_ERROR;
    }
    // A synchronous read reports only logical bytes, as original archive
    // overlay callers require for their aligned request lengths. No callback.
    info->cb.currTransferSize = info->cb.transferredSize = count;
    info->cb.state = DVD_STATE_END; result = DvdStatus::ready;
    return static_cast<std::int32_t>(count);
}
bool DvdProvider::entryPath(std::int32_t entry, char* output, std::uint32_t capacity) {
    if (!bound()) return false;
    result = DvdStatus::invalidArgument;
    if (entry < 0 || !output || !capacity) return false;
    output[0] = '\0';
    RegistryAccess access;
    for (const auto& slot : slots) if (slot.path[0] && slot.file.entryIndex() == std::uint32_t(entry)) {
        if (!disc.readFile(slot.file, 0, nullptr, 0)) { result = DvdStatus::ioError; return false; }
        const auto bytes = std::strlen(slot.path.data()) + 1;
        if (bytes > capacity) return false;
        std::memcpy(output, slot.path.data(), bytes); result = DvdStatus::ready; return true;
    }
    result = DvdStatus::unsupported;
    return false;
}
std::int32_t DvdProvider::pathEntry(const char* path) {
    if(!bound())return -1;
    if(path && path[0]=='/'){
        // Absolute names depend only on the validated, immutable FST. The
        // process-owned disc stays mounted until every game worker has exited.
        std::uint32_t index;
        return found(disc.findEntry(path,index)) ? static_cast<std::int32_t>(index) : -1;
    }
    std::array<char, 1024> resolved{};
    if (!absolutePath(path, resolved, false)) return -1;
    std::uint32_t index = 0;
    if (!found(disc.findEntry(resolved.data(), index))) return -1;
    result=DvdStatus::ready;return static_cast<std::int32_t>(index);
}
bool DvdProvider::changeDirectory(const char* path) {
    if (!bound()) return false;
    std::array<char, 1024> resolved{};
    if (!absolutePath(path, resolved, true)) return false;
    DiscDirectory directory;
    if (!found(disc.findDirectory(resolved.data(), directory))) return false;
    RegistryAccess access;
    currentDirectory = directory; currentPath = resolved; return true;
}
bool DvdProvider::currentDirectoryPath(char* output, std::uint32_t capacity) {
    if (!bound()) return false;
    result = DvdStatus::invalidArgument;
    if (!output || !capacity) return false;
    output[0] = 0;
    if (!disc.directoryValid(currentDirectory)) { result = DvdStatus::ioError; return false; }
    const auto bytes = std::min<std::size_t>(std::strlen(currentPath.data()), capacity - 1);
    std::memcpy(output, currentPath.data(), bytes); output[bytes] = 0;
    result = DvdStatus::ready; return true;
}
bool DvdProvider::directoryMatches(const DirectorySlot& slot, const DVDDir* info) const {
    return slot.info == info && info && disc.directoryValid(slot.directory) &&
           info->entryNum == slot.directory.entryIndex() && info->location == slot.directory.location() &&
           info->next == slot.directory.next();
}
bool DvdProvider::openDirectory(const char* path, DVDDir* info) {
    if (!bound()) return false;
    std::array<char, 1024> resolved{};
    if (!absolutePath(path, resolved, true)) return false;
    std::uint32_t index = 0;
    if (!found(disc.findEntry(resolved.data(), index))) return false;
    return openDirectoryEntry(index, info);
}
bool DvdProvider::openDirectoryEntry(std::int32_t index, DVDDir* info) {
    if (!bound()) return false;
    result = DvdStatus::invalidArgument;
    if (index < 0 || !info) return false;
    for (const auto& slot : directories) if (slot.info == info) return false;
    DiscDirectory directory;
    if (!found(disc.openDirectory(index, directory))) return false;
    auto slot = std::find_if(directories.begin(), directories.end(), [](const auto& value) { return !value.info; });
    if (slot == directories.end()) { result = DvdStatus::exhausted; return false; }
    slot->info = info; slot->directory = directory; slot->entry = {};
    *info = {directory.entryIndex(), directory.location(), directory.next()};
    result = DvdStatus::ready; return true;
}
bool DvdProvider::readDirectory(DVDDir* info, DVDDirEntry* output) {
    if (!bound()) return false;
    result = DvdStatus::invalidArgument;
    if (!info || !output) return false;
    *output = {};
    for (auto& slot : directories) if (slot.info == info) {
        if (!directoryMatches(slot, info)) { result = DvdStatus::ioError; return false; }
        if (!found(disc.readDirectory(slot.directory, slot.entry))) return false;
        info->location = slot.directory.location();
        *output = {slot.entry.index, slot.entry.directory, slot.entry.name.data()};
        return true;
    }
    return false;
}
bool DvdProvider::rewindDirectory(DVDDir* info) {
    if (!bound()) return false;
    result = DvdStatus::invalidArgument;
    for (auto& slot : directories) if (directoryMatches(slot, info)) {
        if (!disc.rewindDirectory(slot.directory)) { result = DvdStatus::ioError; return false; }
        slot.entry = {}; info->location = slot.directory.location();
        result = DvdStatus::ready; return true;
    }
    return false;
}
bool DvdProvider::closeDirectory(DVDDir* info) {
    if (!bound()) return false;
    result = DvdStatus::invalidArgument;
    if (!info) return false;
    for (auto& slot : directories) if (slot.info == info) {
        slot = {}; *info = {}; result = DvdStatus::ready; return true;
    }
    return false;
}
bool DvdProvider::diskID(DVDDiskID* output) {
    static_assert(sizeof(DVDDiskID)==32);
    if(!bound())return false;
    if(output)std::memcpy(output,data::discHeader().data(),sizeof(DVDDiskID));
    result=DvdStatus::ready;return true;
}
}
// The drive state is one atomic published by the disc observer: reading it
// needs no service lock. The audio mixer reads it in every subframe, inside
// the JAS lock (JASAramStream::dvdErrorCheck); behind the service lock it
// waited for every disc read of the loader thread (up to hundreds of ms) and
// for the game thread's directory walks (Alpha 12 console, F_SP00 minigame:
// the mixer busy as long as the game's update, 9.5 ms of each 16.7 ms block).
extern "C" s32 DVDGetDriveStatus(){ return driveStatus.load(std::memory_order_acquire);}
extern "C" BOOL DVDCheckDisk(){ return DVDGetDriveStatus()==DVD_STATE_END;}
extern "C" BOOL DVDLowReadDiskID(DVDDiskID* output,DVDLowCallback callback) {
    if(!currentProvider() || !currentProvider()->diskID(output))return false;
    if(callback)callback(0); // Same successful completion code as pinned Aurora.
    return true;
}
extern "C" s32 DVDConvertPathToEntrynum(const char* path) {
    auto* provider=currentProvider();
    return provider?provider->pathEntry(path):-1;
}
extern "C" BOOL DVDOpen(const char* path, DVDFileInfo* info) {
    return currentProvider() && currentProvider()->open(path, info);
}
extern "C" BOOL DVDChangeDir(const char* path) { RegistryAccess access;
    return currentProvider() && currentProvider()->changeDirectory(path);
}
extern "C" BOOL DVDGetCurrentDir(char* output, u32 capacity) { RegistryAccess access;
    return currentProvider() && currentProvider()->currentDirectoryPath(output, capacity);
}
extern "C" BOOL DVDFastOpenDir(s32 entry, DVDDir* info) { RegistryAccess access;
    return currentProvider() && entry >= 0 && std::uint64_t(entry) <= INT32_MAX &&
           currentProvider()->openDirectoryEntry(static_cast<std::int32_t>(entry), info);
}
extern "C" int DVDOpenDir(const char* path, DVDDir* info) { RegistryAccess access;
    return currentProvider() && currentProvider()->openDirectory(path, info);
}
extern "C" int DVDReadDir(DVDDir* info, DVDDirEntry* output) { RegistryAccess access;
    return currentProvider() && currentProvider()->readDirectory(info, output);
}
extern "C" int DVDCloseDir(DVDDir* info) { RegistryAccess access;
    return currentProvider() && currentProvider()->closeDirectory(info);
}
extern "C" void DVDRewindDir(DVDDir* info) { RegistryAccess access;
    if (currentProvider()) currentProvider()->rewindDirectory(info);
}
extern "C" BOOL DVDFastOpen(s32 entry,DVDFileInfo* info) {
    if(!currentProvider() || entry<0 || std::uint64_t(entry)>INT32_MAX)return false;
    return currentProvider()->openEntry(static_cast<std::int32_t>(entry),info);
}
extern "C" s32 DVDGetFileInfoStatus(const DVDFileInfo* info) {
    return currentProvider()?currentProvider()->fileStatus(info):DVD_STATE_FATAL_ERROR;
}
extern "C" s32 DVDGetCommandBlockStatus(const DVDCommandBlock* block) {
    return currentProvider()?currentProvider()->commandStatus(block):DVD_STATE_FATAL_ERROR;
}
extern "C" s32 DVDCancel(volatile DVDCommandBlock* block){
    // A read is never cut short: this returns once none of this record's is
    // still writing into its caller's memory.
    const auto* command=const_cast<const DVDCommandBlock*>(block);
    auto* provider=currentProvider();
    if(!provider||!provider->settle(command)||provider->commandStatus(command)!=DVD_STATE_END)return DVD_RESULT_FATAL_ERROR;
    return DVD_RESULT_GOOD;
}
extern "C" BOOL DVDClose(DVDFileInfo* info) {
    return currentProvider() && currentProvider()->close(info);
}
namespace {
s32 readFor(const void* caller, DVDFileInfo* info, void* output, s32 length, s32 offset) {
    if (!currentProvider() || length < 0 || offset < 0 ||
        std::uint64_t(length) > INT32_MAX || std::uint64_t(offset) > INT32_MAX) return DVD_RESULT_FATAL_ERROR;
    return currentProvider()->read(info, output, static_cast<std::int32_t>(length), static_cast<std::int32_t>(offset), caller);
}
}
extern "C" s32 DVDReadPrio(DVDFileInfo* info, void* output, s32 length, s32 offset, s32) {
    return readFor(__builtin_return_address(0), info, output, length, offset);
}
extern "C" BOOL DVDReadAsyncPrio(DVDFileInfo* info,void* output,s32 length,s32 offset,DVDCallback callback,s32) {
    // Finish registry/state updates before invoking user code. The callback may
    // read another file or close this record; nothing touches info afterward.
    const auto count=readFor(__builtin_return_address(0),info,output,length,offset);
    if(count<0)return false;
    info->callback=callback;
    if(callback)callback(count,info);
    return true;
}
extern "C" BOOL DVDConvertEntrynumToPath(s32 entry, char* output, u32 capacity) {
    if (!currentProvider() || entry < 0 || std::uint64_t(entry) > INT32_MAX) return false;
    return currentProvider()->entryPath(static_cast<std::int32_t>(entry), output, capacity);
}

namespace dusk::native {
DiscStatus initializeOriginalDisc(){
    // Retained through process exit: a loader still inside a read at exit can
    // never copy from released memory.
    auto* disc=new Disc;
    // One window for the sound that streams while the other serves a loading
    // archive's header. Whole blocks of data.twilight: a small archive is
    // decoded once here and then copied.
    constexpr unsigned windows=2;
    constexpr std::size_t window=2*data::blockBytes;
#if defined(__3DS__)
    auto* storage=static_cast<unsigned char*>(memalign(64,windows*window));
#else
    auto* storage=static_cast<unsigned char*>(std::malloc(windows*window));
#endif
    auto status=storage&&disc->configureReadAhead(storage,windows*window,windows,window,data::blockBytes)?disc->open():DiscStatus::noMemory;
    if(status==DiscStatus::ready){
        auto* provider=new DvdProvider(*disc);
        if(provider->bound()&&provider->shareWithGameWorkers())return status;
        delete provider;status=DiscStatus::malformed; // no root folder in its table
    }
    delete disc;std::free(storage);
    return status;
}
}
#if defined(__3DS__)
namespace dusk::native {
void reportDiscReaders(unsigned pictures){
    for(auto& r:readers){
        if(!r.caller.load(std::memory_order_acquire))continue;
        const auto reads=r.reads.exchange(0,std::memory_order_relaxed);
        if(!reads)continue;
        const auto bytes=r.bytes.exchange(0,std::memory_order_relaxed),seq=r.sequential.exchange(0,std::memory_order_relaxed),
                   calls=r.sourceCalls.exchange(0,std::memory_order_relaxed);
        std::uint32_t sizes[readSizeClasses];
        for(unsigned i=0;i<readSizeClasses;++i)sizes[i]=r.sizes[i].exchange(0,std::memory_order_relaxed);
        OSReport("Native disc reader %08lx on %08lx, last %u pictures: reads %lu (%lu KiB, sequential %lu, SD calls %lu) by size <=64B/1K/8K/16K/32K/128K/larger %lu/%lu/%lu/%lu/%lu/%lu/%lu\n",
            static_cast<unsigned long>(r.caller.load(std::memory_order_relaxed)),static_cast<unsigned long>(r.thread.load(std::memory_order_relaxed)),
            pictures,static_cast<unsigned long>(reads),static_cast<unsigned long>(bytes/1024),static_cast<unsigned long>(seq),static_cast<unsigned long>(calls),
            static_cast<unsigned long>(sizes[0]),static_cast<unsigned long>(sizes[1]),static_cast<unsigned long>(sizes[2]),static_cast<unsigned long>(sizes[3]),
            static_cast<unsigned long>(sizes[4]),static_cast<unsigned long>(sizes[5]),static_cast<unsigned long>(sizes[6]));
    }
    if(const auto* provider=sharedProvider.load(std::memory_order_acquire)){
        const auto& ahead=provider->image().readAheadState();
        if(ahead.enabled()){
            const auto& st=ahead.stats();
            static std::uint32_t last[9];
            const std::uint32_t now[9]={st.reads.get(),st.readBytes.get(),st.fromMemory.get(),st.partly.get(),st.fills.get(),
                                        st.fillBytes.get(),st.direct.get(),st.directBytes.get(),st.fallbacks.get()};
            std::uint32_t d[9];for(unsigned i=0;i<9;++i){d[i]=now[i]-last[i];last[i]=now[i];}
            if(d[0])OSReport("Native disc read-ahead, last %u pictures: game reads %lu (%lu KiB) from memory %lu, partly %lu; SD fills %lu (%lu KiB), direct %lu (%lu KiB), failed fills %lu\n",
                pictures,static_cast<unsigned long>(d[0]),static_cast<unsigned long>(d[1]/1024),static_cast<unsigned long>(d[2]),
                static_cast<unsigned long>(d[3]),static_cast<unsigned long>(d[4]),static_cast<unsigned long>(d[5]/1024),
                static_cast<unsigned long>(d[6]),static_cast<unsigned long>(d[7]/1024),static_cast<unsigned long>(d[8]));
        }
    }
}
}
#endif
extern "C" void DVDInit(){if(!currentProvider()||!currentProvider()->bound())OSPanic(__FILE__,__LINE__,"Original DVD startup requires validated native disc service");}
