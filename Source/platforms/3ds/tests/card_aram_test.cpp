#include <dolphin/card.h>
#include "../runtime/tour_card.hpp"
#if defined(DUSK_RANDO_ON_DEVICE)
#include "helpers/rando.h"
#include "../runtime/rando_storage.hpp"
#include "../runtime/rando_logic.hpp"
#define DUSK_RANDO_ID "ba7816bf8f01cfea"
#endif
#include "../runtime/aram_profile.hpp"
#include "../runtime/ram_cuts.hpp"
#include <dolphin/ar.h>
#include <cassert>
#include <cstdio>
#include <array>
#include <cstring>
#include <mutex>
#include <map>
#include <stdexcept>
#include <string>
#include <algorithm>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>
namespace {std::map<OSMutex*,std::recursive_mutex> locks;bool callbackRan;}
extern "C" {
void OSInitMutex(OSMutex* m){locks.try_emplace(m);}
void OSLockMutex(OSMutex* m){locks.at(m).lock();}
void OSUnlockMutex(OSMutex* m){locks.at(m).unlock();}
void OSPanic(const char*,int,const char*,...){throw std::runtime_error("Expected native contract rejection");}
void OSReport(const char*,...){}
}
namespace dusk::native{void* aramMemory(u32 address,u32 length);} // helpers/disc_read.h
void completed(uintptr_t p){auto* request=reinterpret_cast<ARQRequest*>(p);assert(request->length==32);callbackRan=true;}
namespace {
// Where Dusklight keeps the save of each version of the game. The test goes from one to the other.
#if defined(DUSK_RANDO)
#define CARD_TEST_ROOT "sdmc:/3ds/zeldatp/randomizer/" DUSK_RANDO_ID
#else
#define CARD_TEST_ROOT "sdmc:/3ds/zeldatp"
#endif
constexpr char usaPath[]=CARD_TEST_ROOT "/USA/Card A/01-GZ2E-gczelda2.gci",palPath[]=CARD_TEST_ROOT "/EUR/Card A/01-GZ2P-gczelda2.gci";
constexpr char folderPath[]="sdmc:/3ds/zeldatp/USA/Card A";
const char* containerPath=usaPath;
constexpr char backupPath[]="sdmc:/3ds/zeldatp/USA/Card A/01-GZ2E-gczelda2.gci.backup";
constexpr char damagedPath[]="sdmc:/3ds/zeldatp/USA/Card A/01-GZ2E-gczelda2.gci.damaged";
constexpr char formattedPath[]="sdmc:/3ds/zeldatp/USA/Card A/01-GZ2E-gczelda2.gci.formatted";
constexpr char oldPath[]="sdmc:/3ds/zeldatp/saves/native-card0.bin"; // versions before v1.0
constexpr char pendingPath[]="sdmc:/3ds/zeldatp/saves/native-card0.pending"; // versions before v1.0
constexpr char keptPath[]="sdmc:/3ds/zeldatp/saves/old_native-card0.bin";
constexpr char keptPendingPath[]="sdmc:/3ds/zeldatp/saves/old_native-card0.pending";
bool exists(const char* path){struct stat st{};return stat(path,&st)==0;}
std::vector<unsigned char> fileBytes(const char* path){
    auto* input=std::fopen(path,"rb");assert(input);
    assert(std::fseek(input,0,SEEK_END)==0);const auto size=std::ftell(input);assert(size>0);
    assert(std::fseek(input,0,SEEK_SET)==0);
    std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
    assert(std::fread(bytes.data(),1,bytes.size(),input)==bytes.size());
    assert(std::fclose(input)==0);return bytes;
}
void writeBytes(const char* path,const std::vector<unsigned char>& bytes){
    auto* output=std::fopen(path,"wb");assert(output);
    assert(std::fwrite(bytes.data(),1,bytes.size(),output)==bytes.size());assert(std::fclose(output)==0);
}
// The same save as a version before v1.0 wrote it: a header of 0x78 bytes, with the status as the console has it.
std::vector<unsigned char> oldBytes(const std::vector<unsigned char>& gci){
    CARDStat stat{};
    const auto number=[&](int at,int bytes){u32 value{};while(bytes--)value=value<<8|gci[at++];return value;};
    std::memcpy(stat.gameName,&gci[0],4);std::memcpy(stat.company,&gci[4],2);stat.bannerFormat=gci[7];
    std::memcpy(stat.fileName,&gci[8],CARD_FILENAME_MAX);
    stat.iconAddr=number(44,4);stat.iconFormat=u16(number(48,2));stat.iconSpeed=u16(number(50,2));stat.length=number(56,2)*8192;stat.commentAddr=number(60,4);
    std::vector<unsigned char> all(12+sizeof(stat));
    std::memcpy(all.data(),"DSVCARD1\1\0\0",12);std::memcpy(&all[12],&stat,sizeof(stat));
    all.insert(all.end(),gci.begin()+64,gci.end());
    assert(all.size()==0x78+32768);
    return all;
}
std::vector<unsigned char> containerBytes(){
    auto* input=std::fopen(containerPath,"rb");assert(input);
    assert(std::fseek(input,0,SEEK_END)==0);const auto size=std::ftell(input);assert(size>0);
    assert(std::fseek(input,0,SEEK_SET)==0);
    std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
    assert(std::fread(bytes.data(),1,bytes.size(),input)==bytes.size());
    assert(std::fclose(input)==0);return bytes;
}
}
int main(int argc,char** argv){
    if(argc==2&&!std::strcmp(argv[1],"--aram-tail")){
        using dusk::native::aram::pageStats;
        assert(dusk::native::ramcuts::parse("aramtail=1")==0);
        std::array<u32,3> lengths{};
        assert(ARInit(lengths.data(),lengths.size())==0x4000);
        const auto size=ARGetSize();
        const auto prefix=pageStats(0,size).committedBytes;
        assert(size-prefix==1536*1024);
        // A load may write by itself only where all of it is already there.
        using dusk::native::aramMemory;
        auto* const storage=static_cast<u8*>(ARGetStorageAddress());
        assert(aramMemory(0x4000,prefix-0x4000)==storage+0x4000&&aramMemory(prefix-32,32)==storage+prefix-32);
        assert(!aramMemory(prefix-32,64)&&!aramMemory(prefix,32)&&!aramMemory(0x4000,0)&&!aramMemory(0xffffffe0,64));
        alignas(32) std::array<u8,32> source{},output{};
        source.fill(0x3c);
        output.fill(0xff);
        ARQRequest request{};
        const auto read=[&](u32 offset){
            ARQPostRequest(&request,1,ARAM_DIR_ARAM_TO_MRAM,0,offset,reinterpret_cast<uintptr_t>(output.data()),output.size(),nullptr);
        };
        read(prefix);
        assert((output==std::array<u8,32>{})&&pageStats(0,size).committedBytes==prefix);
        // The last 16 bytes on each side must retain their order and content.
        const auto across=prefix-16;
        ARQPostRequest(&request,1,ARAM_DIR_MRAM_TO_ARAM,0,reinterpret_cast<uintptr_t>(output.data()),across,output.size(),nullptr);
        assert(pageStats(0,size).committedBytes==prefix);
        ARQPostRequest(&request,1,ARAM_DIR_MRAM_TO_ARAM,0,reinterpret_cast<uintptr_t>(source.data()),across,source.size(),completed);
        read(across);
        assert(callbackRan&&output==source);
        const auto pages=pageStats(0,size);
        assert(pages.committedBytes==size&&pages.zeroBytes==size-8192&&pages.lastNonzeroPageEnd==prefix+4096);
        assert(pages.tailCommitOffset==prefix&&pages.tailCommitBytes==16);
        read(size-output.size());
        assert((output==std::array<u8,32>{}));
        std::puts("Lazy ARAM tail preserves zero reads, crossing writes, and page accounting");
        return 0;
    }
    // Only this test's working directory is touched; no user/game save input.
    assert(mkdir("sdmc:",0777)==0);assert(mkdir("sdmc:/3ds",0777)==0);
#if defined(DUSK_RANDO_ON_DEVICE)
    {
        using namespace dusk::rando::logic;
        // Area 0 grants event 1 with two copies of item 7. A night-only
        // door connects it to area 1. Merely seeing check 0 grants no item.
        const Word graph[] = {
            magic, 2, 0, 8, 2, 1,2,3,4,5,6,7,8,
            0,1,always, 0,1,always,
            door,0,1,night,2,event,1,
            trigger,0,1,0,2,7,2,
            check,0,0,0,1,always,
            check,1,1,0,2,form,night,
            finish
        };
        Inventory have{};
        bool open[2]{};
        have[7]=1;
        assert(evaluate(graph,have,open) && open[0] && !open[1]);
        have[7]=2;
        assert(evaluate(graph,have,open) && open[0] && open[1]);
        assert(!evaluate(std::span(graph).first(std::size(graph)-1),have,open));
    }
    namespace runs = dusk::rando::storage;
    assert(mkdir("sdmc:/3ds/zeldatp",0777)==0 && mkdir(runs::root,0777)==0);
    assert(mkdir(CARD_TEST_ROOT,0777)==0);
    assert(runs::selected().empty());
    for(const std::string line:{"../0000000000000\n", DUSK_RANDO_ID, DUSK_RANDO_ID "\nextra"}){
        writeBytes(runs::active,{line.begin(),line.end()});
        assert(runs::selected().empty());
    }
    const std::string line=DUSK_RANDO_ID "\n";
    writeBytes(runs::active,{line.begin(),line.end()});
    const auto id=runs::selected();
    assert(id==DUSK_RANDO_ID);
    runs::Bytes data;
    assert(!runs::load(id,data));
    writeBytes(CARD_TEST_ROOT "/run.bin",{'a','b'});
    assert(!runs::load(id,data));
    writeBytes(CARD_TEST_ROOT "/run.bin",{'a','b','c'});
    assert(runs::load(id,data) && data==runs::Bytes({'a','b','c'}));
    dusk::rando::selectCard(id.c_str());
    // Changing active.txt while playing must not redirect an open game's saves.
    writeBytes(runs::active,{'x'});
#endif
    for(const char* game:{"GZ2E","GZ2P"}){
    containerPath=!std::strcmp(game,"GZ2E")?usaPath:palPath;
    const auto formatted=std::string(containerPath)+".formatted",backup=std::string(containerPath)+".backup";
    CARDInit(game,"01");assert(CARDMount(0,nullptr,nullptr)==CARD_RESULT_READY);assert(CARDCheck(0)==CARD_RESULT_READY);
    CARDFileInfo file{};assert(CARDOpen(0,"gczelda2",&file)==CARD_RESULT_NOFILE);
    assert(CARDCreate(0,"gczelda2",32768,&file)==CARD_RESULT_READY);
    std::array<unsigned char,8192> data{},read{};data.fill(0xa5);
    assert(CARDWrite(&file,data.data(),data.size(),16384)==CARD_RESULT_READY);
    assert(CARDRead(&file,read.data(),read.size(),16384)==CARD_RESULT_READY&&data==read);
    CARDStat stat{};assert(CARDGetStatus(0,0,&stat)==CARD_RESULT_READY);stat.iconAddr=123;stat.commentAddr=256;
    assert(!std::memcmp(stat.gameName,game,4)&&!std::memcmp(stat.company,"01",2));
    assert(CARDSetStatus(0,0,&stat)==CARD_RESULT_READY);assert(CARDClose(&file)==CARD_RESULT_READY);
    assert(CARDUnmount(0)==CARD_RESULT_READY);assert(CARDMount(0,nullptr,nullptr)==CARD_RESULT_READY);
    assert(CARDOpen(0,"gczelda2",&file)==CARD_RESULT_READY);assert(CARDGetStatus(0,0,&stat)==CARD_RESULT_READY&&stat.iconAddr==123);
    assert(CARDRead(&file,read.data(),read.size(),16384)==CARD_RESULT_READY&&data==read);
    assert(CARDCreate(0,"other",8192,&file)==CARD_RESULT_EXIST);
    assert(CARDWrite(&file,data.data(),data.size(),32768)==CARD_RESULT_FATAL_ERROR);
    assert(CARDRead(&file,read.data(),read.size(),-1)==CARD_RESULT_FATAL_ERROR);
    assert(CARDUnmount(0)==CARD_RESULT_READY);
    const auto originalStat=stat;
    const auto originalBytes=containerBytes();
    // The header that Dolphin and Dusklight read, big-endian.
    assert(originalBytes.size()==64+32768&&!std::memcmp(originalBytes.data(),game,4)&&!std::memcmp(&originalBytes[4],"01\xff",3));
    assert(!std::memcmp(&originalBytes[8],"gczelda2\0",9)&&!std::memcmp(&originalBytes[44],"\0\0\0\x7b",4));
    assert(!std::memcmp(&originalBytes[52],"\4\0\0\5\0\4\xff\xff\0\0\1\0",12));
    const char* foreignGame=!std::strcmp(game,"GZ2E")?"GZ2P":"GZ2E";
    auto reopenOwned=[&]{
        CARDInit(game,"01");assert(CARDMount(0,nullptr,nullptr)==CARD_RESULT_READY);
        assert(CARDCheck(0)==CARD_RESULT_READY);
        CARDFileInfo reopened{};assert(CARDOpen(0,"gczelda2",&reopened)==CARD_RESULT_READY);
        CARDStat restored{};assert(CARDGetStatus(0,0,&restored)==CARD_RESULT_READY);
        assert(!std::memcmp(restored.gameName,game,4)&&!std::memcmp(restored.company,"01",2));
        assert(!std::strcmp(restored.fileName,originalStat.fileName)&&restored.length==originalStat.length);
        assert(restored.iconAddr==originalStat.iconAddr&&restored.commentAddr==originalStat.commentAddr);
        read.fill(0);assert(CARDRead(&reopened,read.data(),read.size(),16384)==CARD_RESULT_READY&&read==data);
        assert(CARDClose(&reopened)==CARD_RESULT_READY);assert(CARDUnmount(0)==CARD_RESULT_READY);
        assert(containerBytes()==originalBytes);
    };
    for(bool foreignMaker:{false,true}){
        const char* attemptedGame=foreignMaker?game:foreignGame;
        const char* attemptedMaker=foreignMaker?"02":"01";
        // Each version and each maker has a name of its own. Somebody gave the file the name of the other one.
        const char* own=containerPath;
        auto moved=std::string(foreignMaker?containerPath:!std::strcmp(game,"GZ2E")?palPath:usaPath);
        if(foreignMaker)moved.replace(moved.find("/01-"),4,"/02-");
        CARDInit(attemptedGame,attemptedMaker);assert(CARDMount(0,nullptr,nullptr)==CARD_RESULT_READY);
        assert(std::rename(own,moved.c_str())==0);containerPath=moved.c_str();
        CARDFileInfo denied{};
        assert(CARDOpen(0,"gczelda2",&denied)==CARD_RESULT_NOPERM);
        assert(containerBytes()==originalBytes);
        CARDStat foreignStat{};
        assert(CARDGetStatus(0,0,&foreignStat)==CARD_RESULT_NOPERM);
        assert(containerBytes()==originalBytes);
        assert(CARDCheck(0)==CARD_RESULT_NOPERM);
        assert(containerBytes()==originalBytes);
        assert(CARDCreate(0,"other",8192,&denied)==CARD_RESULT_NOPERM);
        assert(containerBytes()==originalBytes);
        // Retain the real original file info across reinit: ownership must be checked on load too.
        std::array<unsigned char,8192> untouched{};untouched.fill(0x5a);read=untouched;
        assert(CARDRead(&file,read.data(),read.size(),16384)==CARD_RESULT_NOPERM&&read==untouched);
        assert(containerBytes()==originalBytes);
        assert(CARDWrite(&file,untouched.data(),untouched.size(),16384)==CARD_RESULT_NOPERM);
        assert(containerBytes()==originalBytes);
        foreignStat=originalStat;foreignStat.iconAddr=456;foreignStat.commentAddr=512;
        std::memcpy(foreignStat.gameName,attemptedGame,4);std::memcpy(foreignStat.company,attemptedMaker,2);
        assert(CARDSetStatus(0,0,&foreignStat)==CARD_RESULT_NOPERM);
        assert(containerBytes()==originalBytes);
        assert(CARDFormat(0)==CARD_RESULT_NOPERM);
        assert(containerBytes()==originalBytes);
        assert(CARDUnmount(0)==CARD_RESULT_READY);
        assert(std::rename(moved.c_str(),own)==0);containerPath=own;
        reopenOwned();
    }
    for(bool foreignMaker:{false,true}){
        CARDInit(game,"01");assert(CARDMount(0,nullptr,nullptr)==CARD_RESULT_READY);
        auto changedOwner=originalStat;
        if(foreignMaker)std::memcpy(changedOwner.company,"02",2);
        else std::memcpy(changedOwner.gameName,foreignGame,4);
        assert(CARDSetStatus(0,0,&changedOwner)==CARD_RESULT_NOPERM);
        assert(containerBytes()==originalBytes);
        assert(CARDUnmount(0)==CARD_RESULT_READY);
        reopenOwned();
    }
    // Formatting keeps the old container aside instead of refusing.
    CARDInit(game,"01");assert(CARDMount(0,nullptr,nullptr)==CARD_RESULT_READY);
    assert(CARDFormat(0)==CARD_RESULT_READY);
    assert(!exists(containerPath)&&!exists(backup.c_str())&&fileBytes(formatted.c_str())==originalBytes);
    assert(CARDCheck(0)==CARD_RESULT_READY);
    {CARDFileInfo none{};assert(CARDOpen(0,"gczelda2",&none)==CARD_RESULT_NOFILE);}
    assert(CARDUnmount(0)==CARD_RESULT_READY);
    assert(std::remove(formatted.c_str())==0);
    }
    const auto mount=[](const char* game){containerPath=!std::strcmp(game,"GZ2E")?usaPath:palPath;CARDInit(game,"01");assert(CARDMount(0,nullptr,nullptr)==CARD_RESULT_READY);};
    // Every byte of the last sector is the given one, and the file has a status.
    const auto save=[](unsigned char value){
        CARDFileInfo file{};const auto opened=CARDOpen(0,"gczelda2",&file);
        if(opened==CARD_RESULT_NOFILE){if(const auto made=CARDCreate(0,"gczelda2",32768,&file);made!=CARD_RESULT_READY)return made;}
        else if(opened!=CARD_RESULT_READY)return opened;
        std::array<unsigned char,8192> data{};data.fill(value);
        if(const auto written=CARDWrite(&file,data.data(),data.size(),0x6000);written!=CARD_RESULT_READY)return written;
        CARDStat stat{};if(const auto got=CARDGetStatus(0,0,&stat);got!=CARD_RESULT_READY)return got;
        stat.commentAddr=0x2400;return CARDSetStatus(0,0,&stat);
    };
    const auto loaded=[]{
        CARDFileInfo file{};unsigned char value{};
        const auto opened=CARDOpen(0,"gczelda2",&file);
        return opened!=CARD_RESULT_READY?opened:CARDRead(&file,&value,1,0x7fff)==CARD_RESULT_READY?s32(value):-100;
    };
    assert(mkdir("sdmc:/3ds/zeldatp/saves",0777)==0);
#if defined(DUSK_RANDO)
    // Leave valid saves in both vanilla formats. Neither can seed an empty
    // randomized card, or be moved aside by format or by backup recovery.
    mount("GZ2E");assert(save(1)==CARD_RESULT_READY);
    const auto original=containerBytes(),legacy=oldBytes(original);
    assert(CARDFormat(0)==CARD_RESULT_READY);
    assert(mkdir("sdmc:/3ds/zeldatp/USA",0777)==0&&mkdir(folderPath,0777)==0);
    constexpr char vanilla[]="sdmc:/3ds/zeldatp/USA/Card A/01-GZ2E-gczelda2.gci";
    writeBytes(vanilla,original);writeBytes(backupPath,original);writeBytes(oldPath,legacy);
    mount("GZ2E");assert(loaded()==CARD_RESULT_NOFILE&&save(2)==CARD_RESULT_READY);
    const auto seeded=containerBytes();
    CARDFileInfo opened{};unsigned char last=3;
    assert(CARDOpen(0,"gczelda2",&opened)==CARD_RESULT_READY);
    assert(CARDWrite(&opened,&last,1,0x7fff)==CARD_RESULT_READY);
    assert(fileBytes(CARD_TEST_ROOT "/USA/Card A/01-GZ2E-gczelda2.gci.backup")==seeded);
    mount("GZ2P");assert(loaded()==CARD_RESULT_NOFILE&&save(4)==CARD_RESULT_READY);
    assert(std::remove(usaPath)==0);
    mount("GZ2E");assert(loaded()==2&&CARDFormat(0)==CARD_RESULT_READY);
    mount("GZ2P");assert(loaded()==4);
    dusk::native::useTourCard();
    assert(loaded()==CARD_RESULT_NOFILE&&save(5)==CARD_RESULT_READY);
    assert(fileBytes(CARD_TEST_ROOT "/tour-card/EUR/Card A/01-GZ2P-gczelda2.gci").back()==5);
    assert(fileBytes(palPath).back()==4&&fileBytes(vanilla)==original&&fileBytes(backupPath)==original);
    assert(fileBytes(oldPath)==legacy&&!exists(keptPath));
    std::puts("Seed card ignores vanilla GCI and legacy saves across replacement, recovery, format and tour");
    return 0;
#endif
    // Alpha 0 leftovers: a created but never written container (blank status,
    // zero body) and the .pending of its failed first write are no save, so the
    // game offers to create one again.
    {
        mount("GZ2E");
        CARDFileInfo created{};assert(CARDCreate(0,"gczelda2",32768,&created)==CARD_RESULT_READY);
        mount("GZ2E");assert(CARDCheck(0)==CARD_RESULT_READY&&loaded()==CARD_RESULT_NOFILE);
        auto blank=containerBytes();
        std::fill(blank.begin()+44,blank.begin()+52,0);std::fill(blank.begin()+60,blank.begin()+64,0);
        assert(std::remove(containerPath)==0);
        blank=oldBytes(blank);writeBytes(oldPath,blank);
        auto failedWrite=blank;failedWrite.back()=0x77;writeBytes(pendingPath,failedWrite);
        mount("GZ2E");assert(CARDCheck(0)==CARD_RESULT_READY&&loaded()==CARD_RESULT_NOFILE);
        assert(save(1)==CARD_RESULT_READY);
        mount("GZ2E");assert(loaded()==1);
        assert(fileBytes(oldPath)==blank&&fileBytes(pendingPath)==failedWrite);
        assert(CARDFormat(0)==CARD_RESULT_READY);
        // Nothing of them comes back after that.
        mount("GZ2E");assert(loaded()==CARD_RESULT_NOFILE);
        assert(fileBytes(keptPath)==blank&&fileBytes(keptPendingPath)==failedWrite);
        assert(std::remove(keptPath)==0&&std::remove(keptPendingPath)==0);
    }
    {
        // A save of an older version becomes the new file at the first look, and its own file is kept, as it was, under
        // another name. When it stopped as it changed the save, .pending is the only copy.
        for(const bool stopped:{false,true}){
            mount("GZ2E");assert(save(0x3c)==CARD_RESULT_READY);
            const auto first=containerBytes(),old=oldBytes(first);
            assert(CARDFormat(0)==CARD_RESULT_READY&&!exists(containerPath)&&!exists(backupPath));
            writeBytes(stopped?pendingPath:oldPath,old);
            // The folder takes no change: the player still has the save, and nothing is lost.
            if(geteuid()!=0){
                assert(chmod(folderPath,0555)==0);
                mount("GZ2E");assert(loaded()==0x3c&&save(0x3d)==CARD_RESULT_IOERROR&&loaded()==0x3c);
                assert(!exists(containerPath)&&fileBytes(stopped?pendingPath:oldPath)==old);
                assert(chmod(folderPath,0777)==0);
            }
            mount("GZ2E");assert(loaded()==0x3c);
            const auto made=containerBytes();
            assert(made.size()==first.size()&&std::equal(first.begin()+44,first.end(),made.begin()+44)&&std::equal(first.begin(),first.begin()+40,made.begin()));
            assert(!exists(oldPath)&&!exists(pendingPath)&&fileBytes(stopped?keptPendingPath:keptPath)==old);
            // The kept file is not read again.
            assert(CARDFormat(0)==CARD_RESULT_READY);
            mount("GZ2E");assert(loaded()==CARD_RESULT_NOFILE&&fileBytes(stopped?keptPendingPath:keptPath)==old);
        }
        // A second one does not take the place of the first.
        mount("GZ2E");assert(save(0x21)==CARD_RESULT_READY);
        const auto another=oldBytes(containerBytes()),first=fileBytes(keptPath);
        assert(CARDFormat(0)==CARD_RESULT_READY);writeBytes(oldPath,another);
        mount("GZ2E");assert(loaded()==0x21&&fileBytes(keptPath)==first);
        assert(fileBytes("sdmc:/3ds/zeldatp/saves/old_2_native-card0.bin")==another);
        // The save was damaged since: the one before it is used, and the damaged file is kept.
        const unsigned char last=0x3e;
        assert(save(0x3e)==CARD_RESULT_READY);const auto second=containerBytes();
        assert(save(0x3f)==CARD_RESULT_READY);
        CARDFileInfo file{};assert(CARDOpen(0,"gczelda2",&file)==CARD_RESULT_READY);
        assert(CARDWrite(&file,&last,1,0x7fff)==CARD_RESULT_READY&&containerBytes().back()==0x3e&&fileBytes(backupPath).back()==0x3f);
        const std::vector<unsigned char> damaged(second.begin(),second.begin()+5000);
        writeBytes(containerPath,damaged);
        mount("GZ2E");assert(CARDCheck(0)==CARD_RESULT_READY&&loaded()==0x3f);
        assert(CARDOpen(0,"gczelda2",&file)==CARD_RESULT_READY);
        assert(CARDWrite(&file,&last,1,0x7fff)==CARD_RESULT_READY);
        assert(fileBytes(damagedPath)==damaged&&fileBytes(backupPath).back()==0x3f);
        mount("GZ2E");assert(loaded()==0x3e);
        // The other version of the game has a save of its own. An old file that belongs to this one is not for it.
        const auto usa=containerBytes(),backup=fileBytes(backupPath);
        writeBytes(oldPath,another);
        mount("GZ2P");assert(loaded()==CARD_RESULT_NOFILE&&save(5)==CARD_RESULT_READY&&save(6)==CARD_RESULT_READY);
        assert(CARDFormat(0)==CARD_RESULT_READY&&fileBytes(oldPath)==another&&std::remove(oldPath)==0);
        containerPath=usaPath;assert(containerBytes()==usa&&fileBytes(backupPath)==backup);
        mount("GZ2E");assert(loaded()==0x3e);
        // The only copy opens but does not read (here it is a folder): it may have been the save, so the
        // game must not offer a new one. It calls the card corrupted, and formatting keeps the file.
        assert(CARDFormat(0)==CARD_RESULT_READY&&mkdir(pendingPath,0777)==0&&std::remove(formattedPath)==0);
        mount("GZ2E");assert(CARDCheck(0)==CARD_RESULT_BROKEN&&loaded()==CARD_RESULT_BROKEN);
        assert(CARDFormat(0)==CARD_RESULT_READY&&!exists(pendingPath)&&!exists(formattedPath)&&exists("sdmc:/3ds/zeldatp/saves/old_2_native-card0.pending"));
        mount("GZ2E");assert(loaded()==CARD_RESULT_NOFILE&&save(0x40)==CARD_RESULT_READY);
        const auto bytes=containerBytes();
        std::array<unsigned char,8192> data{};data.fill(0x3c);
        CARDFileInfo saved{};
        // A tour can start while a real card is mounted. Its writes and format
        // must not reuse the cached save or the real card's replacement paths.
        dusk::native::useTourCard();
        assert(CARDOpen(0,"gczelda2",&saved)==CARD_RESULT_NOFILE);
        assert(CARDCreate(0,"gczelda2",0x6000,&saved)==CARD_RESULT_READY);
        assert(CARDWrite(&saved,data.data(),data.size(),0x4000)==CARD_RESULT_READY);
        assert(CARDClose(&saved)==CARD_RESULT_READY);
        assert(CARDFormat(0)==CARD_RESULT_READY);
        assert(exists("sdmc:/3ds/zeldatp/tour-card/USA/Card A/01-GZ2E-gczelda2.gci.formatted"));
        assert(containerBytes()==bytes);
        assert(CARDUnmount(0)==CARD_RESULT_READY);
        assert(std::remove(containerPath)==0);
    }
    std::array<u32,3> lengths{};assert(ARInit(lengths.data(),lengths.size())==0x4000&&ARGetSize()==16*1024*1024);
    auto at=ARAlloc(32);assert(at==0x4000);ARQRequest request{};alignas(32) std::array<u8,32> source{},output{};source.fill(0x3c);
    ARQPostRequest(&request,1,0,0,reinterpret_cast<uintptr_t>(source.data()),at,32,completed);assert(callbackRan);
    ARQPostRequest(&request,1,1,0,at,reinterpret_cast<uintptr_t>(output.data()),32,nullptr);assert(output==source);
    bool rejected=false;try{ARQPostRequest(&request,1,0,0,reinterpret_cast<uintptr_t>(source.data()),ARGetSize()-16,32,nullptr);}catch(const std::runtime_error&){rejected=true;}assert(rejected);
    u32 size{};assert(ARFree(&size)==0x4000&&size==32);
    std::puts("Actual private card create/write/read/reopen/metadata and ARAM transfer/bounds passed");
}
