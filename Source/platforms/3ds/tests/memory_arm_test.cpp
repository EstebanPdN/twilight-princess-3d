// The memory functions of runtime/memory_arm.S on an interpreter of the ARM
// instructions they use, against a loop over bytes: every length, every way
// the pointers lie on words, every overlap and every place of a difference.
//   memory_arm_test CODE memcpy=ADDRESS memmove=... memset=... memcmp=... [duskMemcpyOverlap=...]
// CODE is the object linked at 0x10000; the last is what a diagnostic build
// calls for a memcpy back to front. A run also fails on an access that is
// not on its own size, a store outside of the destination, a load of a word
// without a byte of the source, a preload of a line without one, a register
// or stack pointer not handed back, and an instruction it does not know.
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
using u8=std::uint8_t;using u32=std::uint32_t;using s32=std::int32_t;

static constexpr u32 codeAt=0x10000,room=0x20000,roomEnd=0x2c000,stackLow=0x2f000,stackTop=0x30000,size=0x30000,caller=0x30f00;
static std::vector<u8> memory(size);
static u32 codeEnd;
static std::string what;
[[noreturn]] static void fail(const char* why,u32 value=0){
    std::printf("FAIL %s: %s (%x)\n",what.c_str(),why,value);
    std::exit(1);
}

struct Range {u32 begin,end;bool holds(u32 at,u32 bytes)const{return begin<end&&at<end&&begin<at+bytes;}bool covers(u32 at,u32 bytes)const{return begin<=at&&at+bytes<=end;}};
static Range writes,reads[2];
static bool words;   // both pointers and the length: lr stays the caller's
static u32 noted,asked[3];static unsigned notes;
static unsigned long long steps,preloads;

struct Cpu {
    std::array<u32,16> r{};
    bool N{},Z{},C{},V{};
    static bool stack(u32 at,u32 bytes){return at>=stackLow&&at+bytes<=stackTop;}
    u32 load(u32 at,u32 bytes){
        if(at%bytes)fail("load not on its size",at);
        if(!stack(at,bytes)&&!reads[0].holds(at,bytes)&&!reads[1].holds(at,bytes))fail("load outside of the source",at);
        u32 v=0;std::memcpy(&v,&memory[at],bytes);return v;
    }
    void store(u32 at,u32 bytes,u32 v){
        if(at%bytes)fail("store not on its size",at);
        if(!stack(at,bytes)&&!writes.covers(at,bytes))fail("store outside of the destination",at);
        std::memcpy(&memory[at],&v,bytes);
    }
    bool pass(u32 c)const{
        switch(c>>1){
        case 0:return Z!=(c&1);case 1:return C!=(c&1);case 2:return N!=(c&1);case 3:return V!=(c&1);
        case 4:return (C&&!Z)!=(c&1);case 5:return (N==V)!=(c&1);case 6:return (!Z&&N==V)!=(c&1);default:return true;
        }
    }
    static u32 shifted(u32 x,u32 kind,u32 n,bool& carry){
        if(!n&&!kind)return x;
        if(!n)fail("a shift by 32 or rrx",kind);
        carry=kind?x>>(n-1)&1:x>>(32-n)&1;
        return kind==0?x<<n:kind==1?x>>n:kind==2?u32(s32(x)>>n):x>>n|x<<(32-n);
    }
    void run(u32 entry){
        const u32 returned=r[14];
        for(u32 pc=entry,n=0;pc!=returned;++n){
            if(noted&&pc==noted){
                if(r[0]!=asked[0]||r[1]!=asked[1]||r[2]!=asked[2]||r[3]!=returned)fail("another copy noted",r[3]);
                ++notes;pc=r[14];r[0]=r[1]=r[2]=r[3]=r[12]=0xdeadbeef;N=!N;Z=!Z;C=!C;
                continue;
            }
            if(n>400000)fail("does not end",pc);
            if(pc<codeAt||pc>=codeEnd||pc&3)fail("runs away",pc);
            if(words&&r[14]!=returned)fail("lr is not the caller's",pc);
            ++steps;
            u32 i;std::memcpy(&i,&memory[pc],4);
            const u32 next=pc+4;r[15]=pc+8;
            const u32 rn=i>>16&15,rd=i>>12&15,rm=i&15;
            if((i&0xfd70f000)==0xf550f000){   // pld
                bool c=false;
                const u32 off=i&0x02000000?shifted(r[rm],i>>5&3,i>>7&31,c):i&0xfff,at=i&0x00800000?r[rn]+off:r[rn]-off;
                if(!reads[0].holds(at&~31u,32))fail("preload outside of the source",at);
                ++preloads;pc=next;continue;
            }
            if(i>>28==15)fail("unknown instruction",i);
            if(!pass(i>>28)){pc=next;continue;}
            if((i&0x0e000000)==0x0a000000){   // b, bl
                if(i&0x01000000)r[14]=next;
                pc=pc+8+u32(s32(i<<8)>>6);continue;
            }
            if((i&0x0ffffff0)==0x012fff10){pc=r[rm];continue;}   // bx
            if((i&0x0fff0ff0)==0x016f0f10){r[rd]=r[rm]?u32(__builtin_clz(r[rm])):32;pc=next;continue;}
            if((i&0x0fff0ff0)==0x06bf0f30){r[rd]=__builtin_bswap32(r[rm]);pc=next;continue;}
            if((i&0x0c000000)==0x04000000&&(i&0x02000010)!=0x02000010){   // ldr, str, ldrb, strb
                bool c=false;
                const u32 off=i&0x02000000?shifted(r[rm],i>>5&3,i>>7&31,c):i&0xfff,moved=i&0x00800000?r[rn]+off:r[rn]-off;
                const bool before=i&0x01000000;const u32 at=before?moved:r[rn],bytes=i&0x00400000?1:4;
                const u32 v=i&0x00100000?load(at,bytes):0;
                if(!(i&0x00100000))store(at,bytes,r[rd]);
                if(!before||i&0x00200000)r[rn]=moved;
                if(i&0x00100000){if(rd==15)fail("ldr pc",i);r[rd]=v;}
                pc=next;continue;
            }
            if((i&0x0e0000f0)==0x000000b0&&i&0x00400000){   // ldrh, strh
                const u32 off=(i>>4&0xf0)|(i&15),moved=i&0x00800000?r[rn]+off:r[rn]-off;
                const bool before=i&0x01000000;const u32 at=before?moved:r[rn];
                const u32 v=i&0x00100000?load(at,2):0;
                if(!(i&0x00100000))store(at,2,r[rd]&0xffff);
                if(!before||i&0x00200000)r[rn]=moved;
                if(i&0x00100000)r[rd]=v;
                pc=next;continue;
            }
            if((i&0x0e000000)==0x08000000){   // ldm, stm
                const u32 count=u32(__builtin_popcount(i&0xffff)),base=r[rn];const bool up=i&0x00800000,before=i&0x01000000;
                const u32 end=up?base+4*count:base-4*count;
                u32 at=up?base+(before?4:0):end+(before?0:4),to=next;
                if(i&0x00200000){if(i>>rn&1)fail("the base is in the list",i);r[rn]=end;}
                for(u32 k=0;k<16;++k)if(i>>k&1){
                    if(i&0x00100000){const u32 v=load(at,4);if(k==15)to=v;else r[k]=v;}
                    else store(at,4,r[k]);
                    at+=4;
                }
                pc=to;continue;
            }
            if((i&0x0c000000)==0&&!((i&0x02000090)==0x90)){   // data processing
                bool carry=C;u32 y;
                if(i&0x02000000){const u32 n=i>>7&30;y=(i&255)>>n|(n?(i&255)<<(32-n):0);if(n)carry=y>>31;}
                else if(i&0x10){
                    const u32 n=r[i>>8&15]&255;
                    if(n>31)fail("a shift of 32 or more",n);
                    y=n?shifted(r[rm],i>>5&3,n,carry):r[rm];
                }else y=shifted(r[rm],i>>5&3,i>>7&31,carry);
                const u32 op=i>>21&15,x=r[rn];const bool set=i&0x00100000;
                bool over=V;u32 z;
                const auto add=[&](u32 a,u32 b,u32 c){const auto w=std::uint64_t(a)+b+c;z=u32(w);carry=w>>32;over=(~(a^b)&(a^z))>>31;};
                switch(op){
                case 0:case 8:z=x&y;break;case 1:case 9:z=x^y;break;case 2:case 10:add(x,~y,1);break;case 3:add(y,~x,1);break;
                case 4:case 11:add(x,y,0);break;case 12:z=x|y;break;case 13:z=y;break;case 14:z=x&~y;break;case 15:z=~y;break;
                default:fail("unknown instruction",i);
                }
                if(set){N=z>>31;Z=!z;C=carry;V=over;}
                else if(op>=8&&op<=11)fail("unknown instruction",i);
                if(op<8||op>11){if(rd==15)fail("a jump by data",i);r[rd]=z;}
                pc=next;continue;
            }
            fail("unknown instruction",i);
        }
    }
};

static u32 entry[4];
static u32 seed=1;
static u32 dice(){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;}
static u32 call(u32 function,u32 a,u32 b,u32 c){
    static Cpu cpu;
    for(auto& r:cpu.r)r=dice();
    const auto before=cpu.r;
    cpu.r[0]=a;cpu.r[1]=b;cpu.r[2]=c;cpu.r[13]=stackTop;cpu.r[14]=caller;
    cpu.N=dice()&1;cpu.Z=dice()&1;cpu.C=dice()&1;cpu.V=dice()&1;
    cpu.run(function);
    for(unsigned k=4;k<12;++k)if(cpu.r[k]!=before[k])fail("a register of the caller changed",k);
    if(cpu.r[13]!=stackTop)fail("the stack pointer changed",cpu.r[13]);
    return cpu.r[0];
}
static void name(const char* f,u32 to,u32 from,u32 n){
    char line[96];std::snprintf(line,sizeof line,"%s(%x, %x, %u)",f,unsigned(to),unsigned(from),unsigned(n));what=line;
}

static std::vector<u8> kept;
// Every byte is as `kept` says.
static void same(){
    if(std::memcmp(&memory[room],&kept[room],roomEnd-room))
        for(u32 at=room;at<roomEnd;++at)if(memory[at]!=kept[at])fail("a byte is wrong",at);
}
static void copy(unsigned function,u32 to,u32 from,u32 n){
    name(function?"memmove":"memcpy",to,from,n);
    writes={to,to+n};reads[0]={from,from+n};reads[1]={0,0};
    const bool backwards=to>from&&to<from+n;
    words=!((to|from|n)&3)&&!(noted&&backwards);
    asked[0]=to;asked[1]=from;asked[2]=n;notes=0;
    std::vector<u8> moved(&memory[from],&memory[from]+n);
    if(n)std::memcpy(&kept[to],moved.data(),n);
    if(call(entry[function],to,from,n)!=to)fail("does not return its destination");
    if(notes!=(noted&&!function&&backwards))fail("noted for the overlap count",notes);
    same();
}
static void set(u32 to,u32 value,u32 n){
    name("memset",to,value,n);
    writes={to,to+n};reads[0]=reads[1]={0,0};words=true;
    std::memset(&kept[to],int(value&255),n);
    if(call(entry[2],to,value,n)!=to)fail("does not return its destination");
    same();
}
static void compare(u32 a,u32 b,u32 n){
    name("memcmp",a,b,n);
    writes={0,0};reads[0]={a,a+n};reads[1]={b,b+n};words=true;
    int want=0;
    for(u32 k=0;k<n&&!want;++k)want=int(memory[a+k])-int(memory[b+k]);
    const int got=int(call(entry[3],a,b,n));
    if(got!=want)fail("another difference",u32(got));
    same();
}
static void poke(u32 at,u8 value){memory[at]=kept[at]=value;}

int main(int argc,char** argv){
    static const char* names[]={"memcpy","memmove","memset","memcmp"};
    for(int k=2;k<argc;++k)for(unsigned f=0;f<4;++f){
        const auto n=std::strlen(names[f]);
        if(!std::strncmp(argv[k],names[f],n)&&argv[k][n]=='=')entry[f]=u32(std::strtoul(argv[k]+n+1,nullptr,16));
    }
    for(int k=2;k<argc;++k)if(!std::strncmp(argv[k],"duskMemcpyOverlap=",18))noted=u32(std::strtoul(argv[k]+18,nullptr,16));
    std::FILE* code=argc>1?std::fopen(argv[1],"rb"):nullptr;
    if(!code||!entry[0]||!entry[1]||!entry[2]||!entry[3]){std::puts("usage: memory_arm_test CODE memcpy=HEX memmove=HEX memset=HEX memcmp=HEX");return 2;}
    codeEnd=codeAt+u32(std::fread(&memory[codeAt],1,room-codeAt,code));
    std::fclose(code);
    for(u32 at=room;at<roomEnd;++at)memory[at]=u8(dice()>>8);
    kept=memory;
    constexpr u32 A=0x21000,B=0x28000;
    unsigned long long cases=0;
    // Apart from each other: every length to 300, every way to lie on eight.
    for(unsigned f=0;f<2;++f)for(u32 n=0;n<=300;++n)for(u32 d=0;d<8;++d)for(u32 s=0;s<8;++s){
        copy(f,A+32*(n&3)+d,B+32*(dice()&3)+s,n);++cases;
    }
    // Long ones, with every start on a line.
    for(const u32 n:{508u,512u,768u,1000u,1001u,1024u,2047u,4096u,9999u})for(u32 k=0;k<32;++k){
        copy(0,A+(k*4&31),B+k,n);copy(0,A+k,B+(k&3),n);copy(0,A+4*(k&7),B+4*(k>>2),n&~3u);cases+=3;
    }
    // Over each other, both ways and at every distance.
    for(unsigned f=0;f<2;++f)for(u32 n=0;n<=200;n+=n<90?1:7)for(int apart=-80;apart<=80;++apart)for(u32 s=0;s<4;++s){
        const u32 from=B+s;copy(f,from+u32(apart),from,n);++cases;
    }
    for(const u32 n:{600u,1024u,3001u})for(int apart=-300;apart<=300;apart+=apart>-40&&apart<40?1:13){copy(0,B+u32(apart),B,n);++cases;}
    for(u32 n=0;n<=300;++n)for(u32 d=0;d<8;++d)for(const u32 value:{0u,0xffu,0x1234567fu,0x100u}){set(A+d,value,n);++cases;}
    for(const u32 n:{512u,524u,1000u,1023u,4096u,9999u})for(u32 k=0;k<32;++k){set(A+k,k,n);++cases;}
    // Equal, then with one byte apart at every place, and with two.
    for(u32 n=0;n<=70;++n)for(u32 d=0;d<4;++d)for(u32 s=0;s<4;++s){
        const u32 a=A+d,b=B+s+4*(n&1);
        for(u32 k=0;k<n;++k)poke(b+k,memory[a+k]);
        poke(b+n,u8(memory[a+n]+1));   // behind the end nothing counts
        compare(a,b,n);++cases;
        for(u32 k=0;k<n;++k){
            const u8 old=memory[b+k];
            const u8 other=u8(old+(dice()&1?1+dice()%255:128));
            if(other==old)continue;
            poke(b+k,other);compare(a,b,n);compare(b,a,n);cases+=2;
            const u32 later=k+dice()%(n-k);
            if(later!=k){const u8 was=memory[b+later];poke(b+later,u8(was+1+dice()%255));compare(a,b,n);++cases;poke(b+later,was);}
            poke(b+k,old);
        }
    }
    for(const u32 n:{512u,1000u,1023u})for(u32 k=0;k<n;k+=k<40||k>n-40?1:37){
        for(u32 q=0;q<n;++q)poke(B+q,memory[A+q]);
        compare(A,B,n);poke(B+k,u8(memory[B+k]^(1u<<(dice()&7))));compare(A,B,n);cases+=2;
    }
    if(!preloads){std::puts("FAIL no long copy preloads its source");return 1;}
    std::printf("PASS %llu calls, %llu instructions, %llu preloads\n",cases,steps,preloads);
}
