#include <dolphin/card.h>
#include "card_batch.hpp"
#include "player_options.hpp"
#include "save_archive.hpp"
#include "tour_card.hpp"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <array>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>
#include <cerrno>
#include <ctime>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
extern "C" void OSReport(const char*,...);
// The save is the GCI file of Dusklight and Dolphin, under the name and in the folder that Dusklight gives it:
//   USA/Card A/01-GZ2E-gczelda2.gci    (EUR for PAL, JAP for Japan)
// so it can go from one to the other as it is. Its header is written here; the
// payload, its duplicate sectors and its checksums are the game's own.
//
// Until v1.0 it was native-card0.bin, a header of this port before the same payload, in saves/ of the
// port's folder, which was /3ds/DuskLight up to the betas. The first start that finds no GCI file
// takes that save over, wherever it is, and then calls the old file old_native-card0.bin: it is never
// changed or deleted, and never read again.
//
// Replacing the file: one of two files is always complete:
//   .backup is written with the save that is on the card   (the save is complete)
//   the save is written                                    (.backup is complete)
// Both are written in place, so neither the directory nor the FAT changes, and
// their first bytes come last: a write that was cut short leaves no save
// (writeFile). The file is mirrored in RAM: reads, status and checks never
// touch the SD, and a CardBatch makes one change of all the writes of a save.
namespace {
constexpr char cardFileName[]="gczelda2"; // the one file the game keeps
constexpr char normalRoot[]="sdmc:/3ds/zeldatp",tourRoot[]="sdmc:/3ds/zeldatp/tour-card";
constexpr const char* oldFolders[]{"sdmc:/3ds/zeldatp/saves/","sdmc:/3ds/zeldatp/","sdmc:/3ds/DuskLight/saves/"}; // the second one for a file copied by hand
const char* root=normalRoot;
std::atomic<bool> tourCardRequested{};
std::atomic<bool> olderSaveLoaded{}; // for the notice on the lower screen (takeOlderSaveLoaded)
constexpr u32 capacity=1024*1024;
constexpr char complete[]="DSVCARD1",unfinished[]="DSVCARD0"; // the second one until all of a file is on the card
struct OldHeader {char magic[8];u32 version;CARDStat stat;}; // of native-card0.bin
constexpr std::size_t gciHeader=64,sector=8192;
struct Header {CARDStat stat;};
bool mounted{};
std::array<char,4> gameId{};
std::array<char,2> makerId{};
// RAM mirror of the container, read once per mount.
enum class Mirror {unknown,absent,present,broken,foreign,unreadable};
Mirror state=Mirror::unknown;Header header{};std::vector<unsigned char> body;
std::size_t known{}; // identity of the save on the card that the mirror was read from, or was last written to
std::size_t playingCard{}; // bound by file selection or a successful manual save
bool collecting{},changed{}; // a CardBatch is open; it holds changes the card does not have
void forget(){state=Mirror::unknown;body.clear();changed=false;}
struct Mutex {OSMutex m;Mutex(){OSInitMutex(&m);}};
bool directory(const char* name){return mkdir(name,0777)==0||errno==EEXIST;}
std::string folder(){
    const char region=gameId[3];
    return std::string(root)+(region=='P'?"/EUR":region=='J'?"/JAP":"/USA");
}
bool directories(){return directory(normalRoot)&&(root==normalRoot||directory(root))&&directory(folder().c_str())&&directory((folder()+"/Card A").c_str());}
struct Guard {
    OSMutex* m;
    Guard(){
        static Mutex value;
        m=&value.m;
        OSLockMutex(m);
        if(root!=tourRoot && tourCardRequested.load(std::memory_order_relaxed)){
            root=tourRoot;
            forget();
            if(mounted)mounted=directories();
        }
    }
    ~Guard(){OSUnlockMutex(m);}
};
bool validLength(u32 length){return length&&length<=capacity&&!(length%sector);}
bool valid(const OldHeader& h){return !std::memcmp(h.magic,complete,8)&&h.version==1&&validLength(h.stat.length)&&std::memchr(h.stat.fileName,0,CARD_FILENAME_MAX);}
bool sameOwner(const CARDStat& stat){return !std::memcmp(stat.gameName,gameId.data(),gameId.size())&&!std::memcmp(stat.company,makerId.data(),makerId.size());}
// The game writes the status of a file last. Without one it is a first save of Alpha 0 that
// never finished: nothing of the player's is in it, and the game would call it corrupt for ever.
bool finished(const CARDStat& stat){return !(stat.iconAddr==~0u&&stat.commentAddr==~0u)&&(stat.commentAddr||stat.bannerFormat||stat.iconAddr||stat.iconFormat);}
using Bytes=std::vector<unsigned char>;
// Where a save can be, in the order that is looked for: the new file, its backup, and then .bin, .pending and
// .backup of each old folder.
enum class Kind {save,backup,pending};
struct Place {Kind kind;int folder=-1;bool operator==(const Place&)const=default;}; // the folder is one of oldFolders
constexpr Place theSave{Kind::save},theBackup{Kind::backup};
constexpr auto everyPlace=[]{
    std::array<Place,2+3*std::size(oldFolders)> all{theSave,theBackup};
    int at=2;
    for(int folder=0;folder<int(std::size(oldFolders));++folder)for(const auto kind:{Kind::save,Kind::pending,Kind::backup})all[at++]={kind,folder};
    return all;
}();
bool isOld(Place place){return place.folder>=0;}
struct Container {
    s32 status{CARD_RESULT_NOFILE};bool exists{},failed{},older{};Place place=theSave;Header h{};Bytes data;
    bool foreign()const{return status==CARD_RESULT_READY&&!sameOwner(h.stat);}
    bool usable()const{return status==CARD_RESULT_READY&&finished(h.stat);}
};
// Unbuffered: one SD call for each read and write, not one for every KiB of the C library's buffer
// (a write costs ~80 ms on a console).
std::FILE* openFile(const char* name,const char* mode){auto* file=std::fopen(name,mode);if(file)std::setvbuf(file,nullptr,_IONBF,0);return file;}
// libctru gives ENOENT for the two results it knows, and the result itself for the rest: a folder that is not there may be one.
bool missing(int code){return code==ENOENT||(code<0&&((u32(code)>>21)&63)==4);}
u32 get(const unsigned char* at,int bytes){u32 value{};while(bytes--)value=value<<8|*at++;return value;}
void put(unsigned char* at,int bytes,u32 value){for(;bytes--;value>>=8)at[bytes]=static_cast<unsigned char>(value);}
// The directory entry of a GameCube card, big-endian: the first 64 bytes of a GCI file.
void encode(const CARDStat& stat,unsigned char* out){
    std::memset(out,0xff,gciHeader);
    std::memcpy(out,stat.gameName,4);std::memcpy(out+4,stat.company,2);
    out[7]=stat.bannerFormat;
    std::memcpy(out+8,stat.fileName,CARD_FILENAME_MAX);
    put(out+40,4,stat.time);put(out+44,4,stat.iconAddr);put(out+48,2,stat.iconFormat);put(out+50,2,stat.iconSpeed);
    out[52]=4;out[53]=0; // for every game to read, never copied
    put(out+54,2,5);put(out+56,2,stat.length/sector); // the first block a file can have, and how many it has
    put(out+60,4,stat.commentAddr);
}
bool decode(const unsigned char* in,CARDStat& stat){
    stat={};
    std::memcpy(stat.gameName,in,4);std::memcpy(stat.company,in+4,2);
    stat.bannerFormat=in[7];
    std::memcpy(stat.fileName,in+8,CARD_FILENAME_MAX);
    stat.time=get(in+40,4);stat.iconAddr=get(in+44,4);stat.iconFormat=u16(get(in+48,2));stat.iconSpeed=u16(get(in+50,2));
    stat.length=get(in+56,2)*sector;stat.commentAddr=get(in+60,4);
    return validLength(stat.length)&&!std::strncmp(stat.fileName,cardFileName,CARD_FILENAME_MAX);
}
// READY is a complete file: a valid header and exactly its length of data. A file that opens but
// does not read is as damaged as a wrong one (the game offers to format, which keeps it); when it does
// not even open, the card is to blame.
Container readFile(const char* name,Place place){
    Container c;c.place=place;
    auto* file=openFile(name,"rb");
    c.exists=file||!missing(errno);
    if(!file){c.failed=c.exists;if(c.failed)c.status=CARD_RESULT_IOERROR;return c;}
    union {OldHeader old;unsigned char bytes[sizeof(OldHeader)];} start{};
    const auto size=isOld(place)?sizeof(OldHeader):gciHeader;
    const auto got=std::fread(start.bytes,1,size,file);
    // A write that never finished. No GCI file starts with either half of the mark.
    const bool stopped=got<size||!std::memcmp(start.bytes,unfinished,8)||(!isOld(place)&&(!std::memcmp(start.bytes,unfinished,4)||!std::memcmp(start.bytes+4,unfinished+4,4)));
    bool okay=got==size&&!stopped;
    if(okay&&isOld(place)){okay=valid(start.old)&&!std::strcmp(start.old.stat.fileName,cardFileName);c.h.stat=start.old.stat;}
    else if(okay)okay=decode(start.bytes,c.h.stat);
    if(okay){c.data.resize(c.h.stat.length+1);okay=std::fread(c.data.data(),1,c.data.size(),file)==c.h.stat.length;c.data.resize(c.h.stat.length);}
    c.failed=std::ferror(file)!=0;
    c.status=c.failed?CARD_RESULT_BROKEN:okay?CARD_RESULT_READY:stopped?CARD_RESULT_NOFILE:CARD_RESULT_BROKEN;
    std::fclose(file);
    return c;
}
// A read can fail once and work the next time (a loose card, a console that just woke up).
Container readSteady(const char* name,Place place){
    auto c=readFile(name,place);
    for(int again=0;again<2&&c.failed;++again){usleep(100000);c=readFile(name,place);}
    return c;
}
Bytes image(const Header& h,const Bytes& data){
    Bytes all(gciHeader+data.size());
    encode(h.stat,all.data());if(!data.empty())std::memcpy(all.data()+gciHeader,data.data(),data.size());
    return all;
}
// Tells one save from another. 0 is none.
std::size_t identity(const Header& h,const Bytes& data){
    if(!finished(h.stat))return 0;
    const auto all=image(h,data);
    return std::hash<std::string_view>{}({reinterpret_cast<const char*>(all.data()),all.size()})|1;
}
std::size_t identity(const Container& c){return c.usable()?identity(c.h,c.data):0;}
// The game reads its writes back to find a bad card. Those reads only see the
// copy in memory, so it is done here.
bool holds(const char* name,const Bytes& all){
    auto* file=openFile(name,"rb");if(!file)return false;
    Bytes back(all.size()+1);
    const bool same=std::fread(back.data(),1,back.size(),file)==all.size()&&!std::memcmp(back.data(),all.data(),all.size());
    std::fclose(file);
    return same;
}
// In place when a file of the same size is there; anew when there is none, or when it does not take the write.
bool writeFile(const char* name,Bytes all){
    for(const char* mode:{"r+b","wb"}){
        auto* file=openFile(name,mode);if(!file)continue;
        const auto put=[&](const void* data,std::size_t bytes){return std::fseek(file,0,SEEK_SET)==0&&std::fwrite(data,1,bytes,file)==bytes&&fsync(fileno(file))==0;};
        bool okay=mode[0]=='w'||(std::fseek(file,0,SEEK_END)==0&&std::ftell(file)==long(all.size()));
        if(okay){
            // Each step is on the card before the next one starts.
            unsigned char first[8];std::memcpy(first,all.data(),8);
            std::memcpy(all.data(),unfinished,8);
            okay=put(unfinished,8)&&put(all.data(),all.size())&&put(first,8);
            std::memcpy(all.data(),first,8);
        }
        if(std::fclose(file)==0&&okay&&holds(name,all))return true;
    }
    return false;
}
// The internal GameCube filename stays unchanged. Neither alternate card
// may import, rename or format the player's pre-GCI saves.
bool normalCard(){return root==normalRoot&&!dusk::native::prefs::speedrunActive;}
std::string gciName(const char* suffix=""){
    const char* ending=root==normalRoot&&dusk::native::prefs::speedrunActive?"-speedrun.gci":".gci";
    return folder()+"/Card A/"+std::string(makerId.data(),makerId.size())+'-'+std::string(gameId.data(),gameId.size())+'-'+cardFileName+ending+suffix;
}
std::string fileName(Place place){
    if(!isOld(place))return gciName(place.kind==Kind::save?"":".backup");
    const auto stem=std::string(oldFolders[place.folder])+"native-card0.";
    if(place.kind==Kind::backup)return stem+std::string(gameId.data(),gameId.size())+".backup"; // one for each version of the game
    return stem+(place.kind==Kind::save?"bin":"pending");
}
// What the SD card has left for each of two files, the save and its .backup. Only asked when there is no save
// or a write failed: a big card can take long to count.
s32 room(){
    struct statvfs sd{};
    if(statvfs("sdmc:/",&sd)!=0)return capacity; // no answer: the write will tell
    const u64 each=u64(sd.f_bfree>2?(sd.f_bfree-2)/2:0)*sd.f_frsize; // whole clusters; two are for the folders
    return each>gciHeader?s32(std::min<u64>(each-gciHeader,capacity)):0;
}
// The errno of a failed rename means nothing: libctru tries the name as a directory next.
bool renameFile(const char* from,const char* to){return (std::remove(to)==0||missing(errno))&&std::rename(from,to)==0;}
// An old save got its new file, or the player gave it up: the name says that it is not read any more. An
// earlier one with that name stays too. A power cut in a rename can take the file away, so this makes a copy with the
// new name, and the old name only goes when the copy is on the card. A full card has no room for one.
bool setAside(Place place){
    const auto name=fileName(place);const auto cut=name.rfind('/')+1;
    Bytes all;
    bool whole=false; // or it can not be read, or is no save at all: then it can only be renamed
    for(int again=0;again<3&&!whole;++again){
        if(again)usleep(100000);
        auto* file=openFile(name.c_str(),"rb");if(!file)return false;
        const long size=std::fseek(file,0,SEEK_END)==0?std::ftell(file):-1;
        const bool fits=size>=8&&size<=long(2*capacity);
        all.resize(fits?size:0);
        whole=fits&&std::fseek(file,0,SEEK_SET)==0&&std::fread(all.data(),1,all.size(),file)==all.size();
        std::fclose(file);
        if(size>=0&&!fits)break;
    }
    for(int number=1;number<100;++number){
        const auto to=name.substr(0,cut)+(number==1?"old_":"old_"+std::to_string(number)+"_")+name.substr(cut);
        unsigned char first[8]{};
        auto* taken=openFile(to.c_str(),"rb");
        if(taken){
            const auto got=std::fread(first,1,sizeof(first),taken);
            std::fclose(taken);
            // One that was cut short is made again, and one that is there already only needs the old name to go.
            if(!whole||(got==sizeof(first)&&std::memcmp(first,unfinished,8)&&!holds(to.c_str(),all)))continue;
        }else if(!missing(errno))return false;
        const bool copied=whole&&(holds(to.c_str(),all)||writeFile(to.c_str(),all));
        const bool done=copied?std::remove(name.c_str())==0:(!whole||room()<s32(all.size()))&&renameFile(name.c_str(),to.c_str());
        OSReport("Native card: the old save %s %s\n",done?"is kept as":"could not be renamed to",to.c_str());
        return done;
    }
    return false;
}
// The three names of one old folder. Those of another version of the game are left alone.
bool setFolderAside(int folder){
    bool done=true;
    for(const auto each:everyPlace){
        if(each.folder!=folder)continue;
        const auto c=readFile(fileName(each).c_str(),each);
        if(c.exists&&!c.foreign())done=setAside(each)&&done;
    }
    return done;
}
// The save, or what is left of it. .backup has the one before a change that was cut short, or before the
// save was damaged. Without either there may be one of an older version of the port, whose newest one could
// be only in .pending.
Container findSave(){
    Container none;bool damaged=false;
    for(const auto place:everyPlace){
        if(isOld(place)&&!normalCard())break;
        auto c=readSteady(fileName(place).c_str(),place);
        if(isOld(place)&&c.foreign())continue;
        if(c.usable()||(place==theSave&&c.foreign())){
            c.older=place.kind==Kind::backup||(isOld(place)&&damaged);
            if(place!=theSave)OSReport("Native card: no complete GCI file; the save is in %s\n",fileName(place).c_str());
            return c;
        }
        // The card does not answer. An older file that it does answer for is not the save.
        if(c.status==CARD_RESULT_IOERROR)return c;
        // This may have been the save: do not say that there is none.
        if(c.failed||(place.kind==Kind::save&&c.status==CARD_RESULT_BROKEN)){
            none.status=CARD_RESULT_BROKEN;damaged=true;
        }
    }
    return none;
}
// A card that is away for a while can hide a save. This looks again at every file that comes before the one that
// was found, or at all of them. The new files are made when there are none, and stay as they are when they are there: so
// they have to be there now, or the card does not answer. An empty one is taken away again.
bool hidesSave(const Container& save){
    for(const auto place:everyPlace){
        if((save.usable()&&place==save.place)||(isOld(place)&&!normalCard()))break;
        const auto name=fileName(place);
        bool empty=false;
        if(!isOld(place)){
            auto* file=openFile(name.c_str(),"ab");if(!file)return true;
            empty=std::fseek(file,0,SEEK_END)==0&&std::ftell(file)==0;
            if(std::fclose(file)!=0)return true;
        }
        const auto c=readFile(name.c_str(),place);
        if(isOld(place)&&(!c.exists||c.foreign()))continue;
        if(c.usable()||!c.exists||c.status==CARD_RESULT_IOERROR)return true;
        // This may have been the save, and there is no other.
        if(!save.usable()&&(c.failed||(place.kind==Kind::save&&c.status==CARD_RESULT_BROKEN)))return true;
        if(empty)std::remove(name.c_str());
    }
    return false;
}
// After a failure nothing in memory is trusted: the next access looks at the card again.
s32 replaceFile(const Header& h,const Bytes& data,bool automatic=false){
    // Only an explicit save can migrate a legacy file or replace a damaged/missing primary.
    const auto save=automatic?readSteady(fileName(theSave).c_str(),theSave):findSave();
    const bool inPlace=save.usable()&&save.place==theSave;
    const char* failed{};
    // A card that comes and goes can hide a save, and show an older one or none as the game looks. A change is
    // only written over the save that it was made from.
    if((save.status!=CARD_RESULT_READY&&save.status!=CARD_RESULT_NOFILE)||save.foreign()||identity(save)!=known||hidesSave(save))failed="find";
    else if(inPlace&&!writeFile(fileName(theBackup).c_str(),image(save.h,save.data)))failed="back up";
    else{
        // From here .backup has the save, or the file of an older version does. A damaged file in its place may be worth a repair.
        const auto name=fileName(theSave);
        if(!inPlace&&readFile(name.c_str(),theSave).status==CARD_RESULT_BROKEN)renameFile(name.c_str(),gciName(".damaged").c_str());
        if(!writeFile(name.c_str(),image(h,data)))failed="write";
        else if(isOld(save.place)&&save.usable())setFolderAside(save.place.folder); // if not, the new file still comes first
    }
    if(!failed){known=identity(h,data);return CARD_RESULT_READY;}
    OSReport("Native card: could not %s the save (errno %d)\n",failed,errno);
    state=Mirror::unknown;
    // The game has its own message for a full card.
    return room()<s32(h.stat.length)?CARD_RESULT_INSSPACE:CARD_RESULT_IOERROR;
}
// Seconds since 2000, as the card's clock counts them.
u32 now(){const auto seconds=std::time(nullptr);return seconds>946684800?u32(seconds-946684800):0;}
// Takes a change: to the card before the call returns, or to memory until the batch is committed.
s32 change(Header h,Bytes&& data){
    h.stat.time=now();
    if(!collecting)if(const auto result=replaceFile(h,data);result!=CARD_RESULT_READY)return result;
    changed=collecting;
    header=h;body=std::move(data);state=Mirror::present;
    return CARD_RESULT_READY;
}
s32 result(){
    switch(state){
    case Mirror::present:return CARD_RESULT_READY;
    case Mirror::absent:return CARD_RESULT_NOFILE;
    case Mirror::broken:return CARD_RESULT_BROKEN;
    case Mirror::foreign:return CARD_RESULT_NOPERM;
    default:return CARD_RESULT_IOERROR;
    }
}
s32 mirror(){
    if(state!=Mirror::unknown&&state!=Mirror::unreadable)return result();
    auto save=findSave();
    if(save.foreign())state=Mirror::foreign;
    else if(save.status==CARD_RESULT_READY){
        state=Mirror::present;header=save.h;body=std::move(save.data);
        if(save.older)olderSaveLoaded.store(true,std::memory_order_relaxed);
    }
    else state=save.status==CARD_RESULT_NOFILE?Mirror::absent:save.status==CARD_RESULT_BROKEN?Mirror::broken:Mirror::unreadable;
    known=state==Mirror::present?identity(header,body):0;
    if(state==Mirror::present&&isOld(save.place)&&finished(header.stat)){
        // Its new file is made now. If the card does not take it, the game still has the save, and the next change tries again.
        const auto before=known;auto next=header;if(!next.stat.time)next.stat.time=now();
        if(replaceFile(next,body)==CARD_RESULT_READY)header=next;
        else{state=Mirror::present;known=before;}
    }
    return result();
}
bool owner(const CARDFileInfo* f){return mounted&&f&&f->chan==0&&f->fileNo==0;}
}

namespace dusk::native::archive {
namespace {
std::string archiveName(int slot) {
    char suffix[24];
    if (slot == inbox) return gciName(".tools/import.gci");
    std::snprintf(suffix, sizeof suffix, ".tools/%02d.gci", slot);
    return gciName(suffix);
}
bool ready() {
    return mounted && !collecting && state == Mirror::present && known && root != tourRoot;
}
// An ordinary GCI has no seed identifier. Never offer a loose import for a run.
bool vanilla() {
    return !std::strcmp(root, "sdmc:/3ds/zeldatp") && gciName().ends_with("-gczelda2.gci");
}
}
bool acceptsImports() {
    Guard guard;
    return ready() && vanilla();
}
Snapshot read(int slot) {
    Guard guard;
    if (!ready() || slot < active || slot > count || (slot == inbox && !vanilla())) return {};
    auto c = slot == active ? findSave() : readSteady(archiveName(slot).c_str(), theSave);
    if (!c.usable() || c.foreign() || (slot == active && identity(c) != known)) return {};
    return {std::move(c.data), c.h.stat.time};
}
int create(const Snapshot& current) {
    Guard guard;
    if (!ready() || current.time != header.stat.time || current.data != body ||
        !directory(gciName(".tools").c_str())) return 0;
    for (int slot = 1; slot <= count; ++slot) {
        const auto name = archiveName(slot);
        // An SD read can wrongly say a file is missing. Open without truncation
        // and check its length on the very handle we will write through.
        auto* f = openFile(name.c_str(), "ab");
        if (!f) return 0;
        const long size = std::fseek(f, 0, SEEK_END) == 0 ? std::ftell(f) : -1;
        if (size != 0) {
            if (std::fclose(f) != 0 || size < 0) return 0;
            continue;
        }
        const auto bytes = image(header, body);
        const bool written = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size() &&
                             fsync(fileno(f)) == 0;
        return std::fclose(f) == 0 && written && holds(name.c_str(), bytes) ? slot : 0;
    }
    return 0;
}
bool erase(int slot, const Snapshot& preview) {
    Guard guard;
    if (!ready() || slot < 1 || slot > count) return false;
    const auto name = archiveName(slot);
    const auto c = readSteady(name.c_str(), theSave);
    return c.usable() && !c.foreign() && c.h.stat.time == preview.time &&
           c.data == preview.data && std::remove(name.c_str()) == 0;
}
} // namespace dusk::native::archive
namespace dusk::native {
void useTourCard(){tourCardRequested.store(true,std::memory_order_relaxed);}
bool takeOlderSaveLoaded(){return olderSaveLoaded.load(std::memory_order_relaxed)&&olderSaveLoaded.exchange(false,std::memory_order_relaxed);}
void selectAutoSaveCard(){
    Guard guard;
    playingCard=state==Mirror::present&&normalCard()?known:0;
}
bool CardBatch::beginAutoSave(){
    Guard guard;
    automatic=mounted&&normalCard()&&state==Mirror::present&&playingCard&&known==playingCard;
    return automatic;
}
CardBatch::CardBatch(){Guard guard;collecting=true;changed=false;}
CardBatch::~CardBatch(){Guard guard;collecting=false;if(changed){changed=false;state=Mirror::unknown;}}
s32 CardBatch::commit(){
    Guard guard;
    // Nothing collected: the card was changed for the tour's one in between.
    if(!changed||(automatic&&(!normalCard()||known!=playingCard)))return CARD_RESULT_IOERROR;
    changed=false;
    header.stat.time=now();
    const auto result=replaceFile(header,body,automatic);
    if(automatic&&result==CARD_RESULT_READY)playingCard=known;
    return result;
}
}
extern "C" {
void CARDInit(const char* game,const char* maker){Guard guard;mounted=false;forget();gameId.fill(0);makerId.fill(0);if(game)std::memcpy(gameId.data(),game,gameId.size());if(maker)std::memcpy(makerId.data(),maker,makerId.size());}
s32 CARDProbeEx(s32 channel,s32* size,s32* sector){if(channel!=0)return CARD_RESULT_NOCARD;if(size)*size=8;if(sector)*sector=8192;return CARD_RESULT_READY;}
s32 CARDMount(s32 channel,void*,CARDCallback){Guard guard;if(channel!=0)return CARD_RESULT_NOCARD;
    // Without room for a folder there is no save either: CARDFreeBlocks will say why.
    if(!directories()&&room())return CARD_RESULT_IOERROR;
    mounted=true;forget();return CARD_RESULT_READY;}
s32 CARDUnmount(s32 channel){Guard guard;if(channel!=0)return CARD_RESULT_NOCARD;mounted=false;forget();return CARD_RESULT_READY;}
s32 CARDCheck(s32 channel){Guard guard;if(channel!=0||!mounted)return CARD_RESULT_NOCARD;const auto status=mirror();return status==CARD_RESULT_NOFILE?CARD_RESULT_READY:status;}
// Formatting keeps the old file aside (.formatted, or old_ for one of an older version); a
// file of another game or region, or one that cannot be read now, is never touched.
s32 CARDFormat(s32 channel){Guard guard;if(channel!=0||!mounted)return CARD_RESULT_NOCARD;
    const auto status=mirror();if(status==CARD_RESULT_NOPERM||status==CARD_RESULT_IOERROR)return status;
    if(state!=Mirror::absent){
        // The copies go first: the next start would take one for the save.
        state=Mirror::unknown;
        if(normalCard())for(int folder=int(std::size(oldFolders));folder--;)if(!setFolderAside(folder))return CARD_RESULT_IOERROR;
        for(const auto place:{theBackup,theSave}){
            const auto name=fileName(place);const auto old=readFile(name.c_str(),place);
            if(old.exists&&!(old.status==CARD_RESULT_NOFILE?std::remove(name.c_str())==0:renameFile(name.c_str(),gciName(".formatted").c_str())))return CARD_RESULT_IOERROR;
        }
        OSReport("Native card: formatted; the save that was there is kept\n");
    }
    state=Mirror::absent;known=0;body.clear();return CARD_RESULT_READY;}
s32 CARDFreeBlocks(s32 channel,s32* bytes,s32* files){Guard guard;if(channel!=0||!mounted)return CARD_RESULT_NOCARD;const auto status=mirror();if(status!=CARD_RESULT_READY&&status!=CARD_RESULT_NOFILE)return status;if(bytes)*bytes=status==CARD_RESULT_READY?capacity-header.stat.length:room();if(files)*files=status==CARD_RESULT_READY?0:1;return CARD_RESULT_READY;}
s32 CARDOpen(s32 channel,const char* name,CARDFileInfo* info){Guard guard;if(channel!=0||!mounted)return CARD_RESULT_NOCARD;if(!name||!info)return CARD_RESULT_FATAL_ERROR;const auto status=mirror();if(status!=CARD_RESULT_READY)return status;if(std::strncmp(name,header.stat.fileName,CARD_FILENAME_MAX))return CARD_RESULT_NOFILE;*info={0,0,0,static_cast<s32>(header.stat.length),0};return CARD_RESULT_READY;}
s32 CARDClose(CARDFileInfo* info){Guard guard;if(!owner(info))return CARD_RESULT_NOFILE;*info={-1,-1,0,0,0};return CARD_RESULT_READY;}
s32 CARDCreate(s32 channel,const char* name,u32 bytes,CARDFileInfo* info){Guard guard;if(channel!=0||!mounted)return CARD_RESULT_NOCARD;if(!name||!info||!bytes||bytes>capacity||bytes%8192)return CARD_RESULT_FATAL_ERROR;if(std::strlen(name)>=CARD_FILENAME_MAX)return CARD_RESULT_NAMETOOLONG;
    const auto status=mirror();if(status!=CARD_RESULT_NOFILE)return status==CARD_RESULT_READY?CARD_RESULT_EXIST:status;
    if(std::strcmp(name,cardFileName))return CARD_RESULT_FATAL_ERROR;
    Header h{};h.stat.iconAddr=h.stat.commentAddr=~0u;h.stat.iconSpeed=1;std::strcpy(h.stat.fileName,name);h.stat.length=bytes;std::memcpy(h.stat.gameName,gameId.data(),gameId.size());std::memcpy(h.stat.company,makerId.data(),makerId.size());
    const auto written=change(h,Bytes(bytes,0));if(written==CARD_RESULT_READY)*info={0,0,0,static_cast<s32>(bytes),0};return written;}
s32 CARDRead(const CARDFileInfo* info,void* data,s32 bytes,s32 offset){Guard guard;if(!owner(info)||!data||bytes<0||offset<0)return CARD_RESULT_FATAL_ERROR;const auto status=mirror();if(status!=CARD_RESULT_READY)return status;
    if(u32(offset)>header.stat.length||u32(bytes)>header.stat.length-u32(offset))return CARD_RESULT_IOERROR;std::memcpy(data,body.data()+offset,bytes);return CARD_RESULT_READY;}
s32 CARDWrite(const CARDFileInfo* info,const void* data,s32 bytes,s32 offset){Guard guard;if(!owner(info)||!data||bytes<0||offset<0)return CARD_RESULT_FATAL_ERROR;const auto status=mirror();if(status!=CARD_RESULT_READY)return status;
    if(u32(offset)>header.stat.length||u32(bytes)>header.stat.length-u32(offset))return CARD_RESULT_FATAL_ERROR;
    auto next=body;std::memcpy(next.data()+offset,data,bytes);return change(header,std::move(next));}
s32 CARDGetStatus(s32 channel,s32 number,CARDStat* stat){Guard guard;if(channel!=0||!mounted)return CARD_RESULT_NOCARD;if(number!=0)return CARD_RESULT_NOFILE;if(!stat)return CARD_RESULT_FATAL_ERROR;const auto status=mirror();if(status==CARD_RESULT_READY)*stat=header.stat;return status;}
s32 CARDSetStatus(s32 channel,s32 number,const CARDStat* stat){Guard guard;if(channel!=0||!mounted)return CARD_RESULT_NOCARD;if(number!=0||!stat)return CARD_RESULT_NOFILE;const auto status=mirror();if(status!=CARD_RESULT_READY)return status;if(!sameOwner(*stat))return CARD_RESULT_NOPERM;
    if(stat->length!=header.stat.length||std::memcmp(stat->fileName,header.stat.fileName,CARD_FILENAME_MAX))return CARD_RESULT_FATAL_ERROR;
    Header h=header;h.stat=*stat;return change(h,Bytes(body));}
s32 CARDGetSerialNo(s32 channel,u64* serial){if(channel!=0||!mounted)return CARD_RESULT_NOCARD;if(!serial)return CARD_RESULT_FATAL_ERROR;*serial=0x4455534b43415244ULL;return CARD_RESULT_READY;}
}
