// Host test of the image bank and the console packers (native/image_bank.hpp,
// native/image_pack.hpp) against the old GX decoder they replace
// (runtime/texture_gx.cpp) and the texture section key (pretexture_store):
// random images of every format, then a bank written by the Mac converter's
// writer (Tools/3ds/image_bank_write.hpp) read back by the console reader,
// whole and damaged. Built and run by Tools/3ds/test_native_engine.py.
#include "../runtime/texture_gx.hpp"
#include "../runtime/pretexture_store.hpp"
#include "../native/image_pack.hpp"
#include "../../../../Tools/3ds/image_bank_write.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <span>
#include <string>
#include <vector>
using namespace dusk;
namespace {
void directTiles(){
    using namespace pica;
    // Each byte value in every position in an I4 tile. Include the exact
    // large HUD case, tiny mips, clamped edges and unaligned destinations.
    std::mt19937 random(313);
    for(unsigned size:{7u,8u,32u,96u,511u,512u}){
        const unsigned mips=size==512?7:1;
        std::vector<uint8_t> b(32);
        b[2]=b[4]=size>>8;b[3]=b[5]=size;b[24]=mips;b[31]=32;
        for(unsigned m=0;m<mips;++m)b.resize(b.size()+imagebank::levelBytes(0,size>>m,size>>m));
        for(unsigned i=32;i<b.size();++i)b[i]=mips>1?uint8_t(i/32+i%32):uint8_t(random());
        imagebank::Shape shape;native::NativeTexturePlan plan;
        assert(imagebank::shapeOf(b,shape));
        assert(native::inspectNativeTexture(b,plan,false,false,true));
        std::vector<uint8_t> reference(plan.outputBytes),guarded(plan.outputBytes+2,0xc3);
        assert(native::decodeNativeTexture(b,plan,reference,false));
        for(bool direct:{false,true}){
            std::fill(guarded.begin()+1,guarded.end()-1,0x55);
            auto out=std::span(guarded).subspan(1,plan.outputBytes);
            auto in=std::span(b).subspan(32);
            assert(!imagepack::pack(shape,in,imagebank::Stored::la4,out.first(out.size()-1),direct));
            assert(!imagepack::pack(shape,in.first(in.size()-1),imagebank::Stored::la4,out,direct));
            assert(imagepack::pack(shape,in,imagebank::Stored::la4,out,direct));
            assert(guarded.front()==0xc3&&guarded.back()==0xc3);
            assert(std::equal(out.begin(),out.end(),reference.begin(),reference.end()));
        }
    }
    std::puts("PASS I4 tiles including 512 by 512, 7 levels, all nibbles, clamped edges and guards");
}
// Where a texel of a level this wide lies, its place worked out bit by bit.
std::size_t placeOf(unsigned width,unsigned x,unsigned y){
    unsigned morton=0;for(unsigned bit=0;bit<3;++bit)morton|=(x>>bit&1)<<2*bit|(y>>bit&1)<<(2*bit+1);
    return (std::size_t(y/8)*(width/8)+x/8)*64+morton;
}
// The half-size level against averages taken by position.
void halfLevels(){
    std::mt19937 random(97);
    for(unsigned w=16;w<=256;w*=2)for(unsigned h=16;h<=256;h*=2){
        std::vector<uint8_t> level(w*h),out(w*h/4+2,0xc3);for(auto& t:level)t=uint8_t(random());
        pica::imagepack::halve(level.data(),w,h,out.data()+1);
        assert(out.front()==0xc3&&out.back()==0xc3);
        for(unsigned y=0;y<h/2;++y)for(unsigned x=0;x<w/2;++x){
            unsigned sum=2;for(unsigned n=0;n<4;++n)sum+=level[placeOf(w,2*x+(n&1),2*y+(n>>1))];
            assert(out[1+placeOf(w/2,x,y)]==sum/4);}
    }
    std::puts("PASS half-size levels: 25 sizes, every texel the average of its four");
}
// The part of a quad a particle is drawn with (native/image_reach.hpp): no
// point outside it may show, with each point's alpha worked out as the GPU
// does, from the texels its filter takes in.
void quadParts(){
    using namespace pica;
    for(unsigned faint=0;faint<256;++faint)for(unsigned alpha=0;alpha<256;++alpha){
        const unsigned least=leastTexel(faint,alpha);
        for(unsigned texel=0;texel<256;++texel)assert((texel>=least)==((2*texel*alpha+255)/510>faint));}
    for(unsigned alpha=1;alpha<255;++alpha)assert(reachStep(alpha)<=reachStep(alpha+1));
    assert(reachStep(1)==0&&reachStep(255)==reachSteps-1);
    // A quad's corners hold an image whole, turned, twice; not in part.
    Held way;const bool none[2]{},both[2]{true,true};
    assert(held({{0,0},{1,0},{1,1},{0,1}},none,way)&&way==(Held{{0,1,3,2},{}}));
    assert(held({{1,0},{1,2},{0,2},{0,0}},both,way)&&way==(Held{{3,0,2,1},{false,true}}));
    assert(!held({{1,0},{1,2},{0,2},{0,0}},none,way)&&!held({{0,0},{1,0},{0,1},{1,1}},none,way));
    assert(!held({{0,0},{.5f,0},{.5f,1},{0,1}},none,way)&&!held({{.1f,0},{1,0},{1,1},{.1f,1}},none,way)&&!held({{0,0},{0,0},{0,1},{0,1}},none,way)&&
           !held({{0,0},{.5f,0},{1,1},{0,1}},none,way));
    std::mt19937 random(53);
    enum Wrap {clamps,repeats,mirrors};
    struct Image {
        unsigned width,height,storedWidth,storedHeight; // as drawn, and with its padding
        std::vector<uint8_t> alpha[2];                  // by position: the image, its half-size level
        Reach reach;
        bool half;Wrap wrap[2];
    };
    const imagebank::Stored formats[]{imagebank::Stored::l8,imagebank::Stored::la8,imagebank::Stored::la4,imagebank::Stored::rgba8};
    const auto make=[&]{
        Image i;const auto format=formats[random()%4];const unsigned bytes=imagebank::bytesPerTexel(format);
        i.storedWidth=8u<<random()%5;i.storedHeight=8u<<random()%5;
        i.width=i.storedWidth-random()%2*random()%(i.storedWidth/2);i.height=i.storedHeight-random()%2*random()%(i.storedHeight/2);
        i.half=format==imagebank::Stored::l8&&i.storedWidth>=16&&i.storedHeight>=16&&random()%2;
        // One texel, or a box of them with brighter ones inside.
        const unsigned left=random()%i.width,top=random()%i.height,right=random()%3?left:left+random()%(i.width-left),bottom=random()%3?top:top+random()%(i.height-top);
        std::vector<uint8_t> level(std::size_t(i.storedWidth)*i.storedHeight*bytes);
        i.alpha[0].resize(level.size()/bytes);
        for(unsigned y=0;y<i.storedHeight;++y)for(unsigned x=0;x<i.storedWidth;++x){
            const unsigned ax=std::min(x,i.width-1),ay=std::min(y,i.height-1); // the padding repeats the last column and row
            unsigned a=ax>=left&&ax<=right&&ay>=top&&ay<=bottom?(ax*7+ay*31+left)*37%256:0;
            if(format==imagebank::Stored::la4)a=a/17*17;
            i.alpha[0][y*i.storedWidth+x]=uint8_t(a);
            auto* t=&level[placeOf(i.storedWidth,x,y)*bytes];
            for(unsigned n=1;n<bytes;++n)t[n]=uint8_t(random());
            t[0]=format==imagebank::Stored::la4?uint8_t(a/17|random()<<4):uint8_t(a);
        }
        if(i.half){
            std::vector<uint8_t> small(level.size()/4);imagepack::halve(level.data(),i.storedWidth,i.storedHeight,small.data());
            i.alpha[1].resize(small.size());
            for(unsigned y=0;y<i.storedHeight/2;++y)for(unsigned x=0;x<i.storedWidth/2;++x)i.alpha[1][y*(i.storedWidth/2)+x]=small[placeOf(i.storedWidth/2,x,y)];
        }
        assert(imagepack::reach(format,level.data(),i.storedWidth,i.storedHeight,i.reach));
        for(unsigned step=0;step<reachSteps;++step){
            Reach::Box box;
            for(unsigned y=0;y<i.storedHeight;++y)for(unsigned x=0;x<i.storedWidth;++x)
                if(const unsigned a=i.alpha[0][y*i.storedWidth+x];a&&reachStep(a)>=step)
                    box={uint8_t(std::min<unsigned>(box.left,x)),uint8_t(std::min<unsigned>(box.top,y)),uint8_t(std::max<unsigned>(box.right,x)),uint8_t(std::max<unsigned>(box.bottom,y))};
            const auto& made=i.reach.boxes[step];
            assert(made.none()==box.none()&&(box.none()||(made.left==box.left&&made.top==box.top&&made.right==box.right&&made.bottom==box.bottom)));
        }
        return i;};
    // The greatest alpha the filter takes in at these image coordinates.
    const auto sampled=[](const Image& i,bool half,const double (&at)[2]){
        const unsigned size[2]{i.storedWidth>>half,i.storedHeight>>half},drawn[2]{i.width,i.height},stored[2]{i.storedWidth,i.storedHeight};
        unsigned texels[2][2],count[2];
        for(unsigned n=0;n<2;++n){
            const double x=at[n]*drawn[n]/stored[n]*size[n]-.5;const int first=int(std::floor(x)),span=int(size[n]);
            count[n]=x>first?2:1;
            for(unsigned k=0;k<2;++k){
                int t=first+int(k);
                if(i.wrap[n]==repeats)t=(t+2*span)%span;
                else if(i.wrap[n]==mirrors){t=(t+2*span)%(2*span);if(t>=span)t=2*span-1-t;}
                texels[n][k]=unsigned(std::clamp(t,0,span-1));
            }
        }
        unsigned most=0;
        for(unsigned y=0;y<count[1];++y)for(unsigned x=0;x<count[0];++x)most=std::max<unsigned>(most,i.alpha[half][texels[1][y]*size[0]+texels[0][x]]);
        return most;};
    unsigned shown=0,cut=0,gone=0;
    for(unsigned n=0;n<4000;++n){
        const unsigned count=1+random()%2,faint=random()%3?0:random()%200,alpha=1+random()%255;
        bool twice[2]{!(random()%4),!(random()%4)};
        Image images[2]{make(),make()};
        const Held way{{0,1,3,2},{twice[0],twice[1]}};
        const unsigned least=leastTexel(faint,alpha);
        QuadPart part;
        for(unsigned k=0;k<count;++k){
            Image& i=images[k];
            for(unsigned side=0;side<2;++side){
                i.wrap[side]=twice[side]?mirrors:Wrap(random()%3);
                if(twice[side])(side?i.height:i.width)=side?i.storedHeight:i.storedWidth; // the GPU mirrors the storage
            }
            if(least>255)part={{0,0},{0,0}};
            else keepReach(part,way,i.reach.boxes[reachStep(least)],{i.width,i.height},i.half,{i.wrap[0]==repeats,i.wrap[1]==repeats});
        }
        gone+=part.none();cut+=!part.none()&&part.area()<1;
        for(unsigned point=0;point<120;++point){
            double share[2],at[2];
            for(unsigned side=0;side<2;++side){
                // Anywhere, or just outside the part.
                const unsigned where=random()%4;const double past=(random()%1000+1)*1e-5;
                share[side]=where==0||part.none()?random()%10001*1e-4:where==1?part.from[side]-past:where==2?part.to[side]+past:part.from[side]+(part.to[side]-part.from[side])*(random()%1001)*1e-3;
                share[side]=std::clamp(share[side],0.,1.);at[side]=share[side]*(twice[side]?2:1);
            }
            bool in=!part.none();
            for(unsigned side=0;side<2;++side)in=in&&share[side]>part.from[side]-1e-6&&share[side]<part.to[side]+1e-6;
            for(unsigned halves=0;halves<4;++halves){
                unsigned a=alpha;bool possible=true;
                for(unsigned k=0;k<count;++k){
                    const bool half=halves>>k&1;if(half&&!images[k].half){possible=false;break;}
                    a=(2*a*sampled(images[k],half,at)+255)/510;
                }
                if(!possible)continue;
                if(a>faint){++shown;assert(in);}
            }
        }
    }
    // One texel alone: a texel to each side of its middle, no more.
    for(unsigned at:{0u,1u,5u,15u}){
        QuadPart one,pair,mirrored,wrapped;const Reach::Box box{uint8_t(at),uint8_t(at),uint8_t(at),uint8_t(at)};
        const unsigned size[2]{16,16};
        keepReach(one,{{0,1,3,2},{}},box,size,false,none);
        keepReach(pair,{{0,1,3,2},{}},box,size,true,none);
        keepReach(mirrored,{{0,1,3,2},{true,true}},box,size,false,none);
        keepReach(wrapped,{{0,1,3,2},{}},box,size,false,both);
        for(unsigned side=0;side<2;++side){
            assert(one.from[side]==std::max(0.f,(at-.5f)/16)&&one.to[side]==std::min(1.f,(at+1.5f)/16));
            assert(pair.from[side]==std::max(0.f,((at&~1u)-1.f)/16)&&pair.to[side]==std::min(1.f,((at|1u)+2.f)/16));
            assert(mirrored.from[side]==std::max(0.f,(at-.5f)/32)&&mirrored.to[side]==std::min(1.f,1-(at-.5f)/32));
            assert(at==0||at==15?wrapped.from[side]==0&&wrapped.to[side]==1:wrapped.from[side]==one.from[side]&&wrapped.to[side]==one.to[side]);
        }
    }
    Reach untouched;const uint8_t texels[128]{};
    assert(!imagepack::reach(imagebank::Stored::rgb565,texels,8,8,untouched)&&!imagepack::reach(imagebank::Stored::rgba5551,texels,8,8,untouched)&&
           !imagepack::reach(imagebank::Stored::l8,nullptr,512,8,untouched));
    std::printf("PASS quad parts: %u quads cut, %u left out, %u points that show all inside; one texel alone keeps two of them a side\n",cut,gone,shown);
    assert(cut>1500&&gone>300&&shown>20000);
}
void decoderEquivalence(){
  std::mt19937 rng(11);unsigned checked=0,packed=0,indexedPacked=0,intensity=0,bad=0,refusedBoth=0;
  const unsigned fmts[]={0,1,2,3,4,5,6,8,9,10,14,7};
  for(int it=0;it<30000;++it){
    unsigned f=fmts[rng()%12];unsigned w,h,mips=1;
    if(rng()%2){w=1u<<(rng()%8);h=1u<<(rng()%8);mips=1+rng()%4;}else{w=1+rng()%300;h=1+rng()%300;}
    if(rng()%50==0){w=0;} 
    std::vector<uint8_t> b(32);b[0]=f;b[2]=w>>8;b[3]=w;b[4]=h>>8;b[5]=h;b[24]=mips;
    std::size_t bytes=0;for(unsigned l=0;l<mips;++l)bytes+=pica::imagebank::levelBytes(f<15?f:0,std::max(1u,w>>l),std::max(1u,h>>l));
    if(rng()%20==0)bytes=bytes?bytes-1:0;
    b[31]=32;b.resize(32+bytes);for(std::size_t i=32;i<b.size();++i)b[i]=rng();
    if(f==5&&rng()%2)for(std::size_t i=32;i<b.size();i+=2)b[i]|=0x80;
    bool indexed=f>=8&&f<=10;
    if(indexed){unsigned limit=f==8?16:f==9?256:16384;unsigned colors=rng()%3?limit:1+rng()%limit;if(colors>4096)colors=1+rng()%4096;
      b[8]=1;b[9]=rng()%3;b[10]=colors>>8;b[11]=colors;uint32_t po=b.size();b[12]=po>>24;b[13]=po>>16;b[14]=po>>8;b[15]=po;
      for(unsigned i=0;i<colors*2;++i)b.push_back(rng());}
    native::NativeTexturePlan plan;pica::imagebank::Shape s;
    bool a=native::inspectNativeTexture(b,plan,false,false,true),c=pica::imagebank::shapeOf(b,s);
    if(a!=c){if(bad<5)std::printf("shape accept differs f%u %ux%u m%u: %d %d\n",f,w,h,mips,a,c);++bad;continue;}
    if(!a){++refusedBoth;continue;}
    ++checked;
    if(s.width!=plan.width||s.height!=plan.height||s.mipCount!=plan.mipCount||s.dataOffset!=plan.dataOffset||s.sourceBytes!=plan.sourceBytes||
       s.paletteEntries!=plan.paletteEntries||s.paletteFormat!=plan.paletteFormat||s.paletteOffset!=plan.paletteOffset){++bad;std::printf("shape fields differ\n");continue;}
    native::PretextureKey pk;if(!native::pretextureKey(b,pk)){++bad;continue;}
    auto k=pica::imagebank::keyOf(s,std::span(b).subspan(s.dataOffset,s.sourceBytes),indexed?std::span<const uint8_t>(b).subspan(s.paletteOffset,s.paletteEntries*2):std::span<const uint8_t>{});
    if(k.imageHash!=pk.imageHash||k.paletteHash!=pk.paletteHash||k.sourceBytes!=pk.sourceBytes||k.width!=pk.width||k.height!=pk.height||
       k.paletteEntries!=pk.paletteEntries||k.gxFormat!=pk.gxFormat||k.mipCount!=pk.mipCount||k.paletteFormat!=pk.paletteFormat){++bad;std::printf("key differs\n");continue;}
    if(pica::imagebank::storedBytes(pica::imagebank::Stored(plan.format),s.width,s.height,s.mipCount)!=plan.outputBytes){++bad;std::printf("stored bytes differ f%u\n",f);continue;}
    if(pica::imagepack::indexedPackable(f)){
      // CI4 and CI8 the bank does not hold: packed on the console through
      // the palette, byte for byte the decoder's output.
      pica::imagebank::Stored st;
      if(!pica::imagepack::indexedStorageOf(s,b,st)||unsigned(st)!=unsigned(plan.format)){++bad;std::printf("indexed storage differs f%u\n",f);continue;}
      std::vector<uint8_t> x(plan.outputBytes,0x5a),y(plan.outputBytes+1,0xa5);
      if(pica::imagepack::packIndexed(s,b,st,std::span(y).first(plan.outputBytes-1))){++bad;std::printf("indexed short output accepted\n");continue;}
      if(!native::decodeNativeTexture(b,plan,x,false)||!pica::imagepack::packIndexed(s,b,st,y)){++bad;std::printf("indexed decode/pack failed\n");continue;}
      if(y.back()!=0xa5||!std::equal(x.begin(),x.end(),y.begin())){++bad;if(bad<5)std::printf("indexed pixels differ f%u %ux%u m%u\n",f,w,h,mips);continue;}
      ++indexedPacked;continue;
    }
    if(!pica::imagepack::packable(f))continue;
    pica::imagebank::Stored st;auto tex=std::span<const uint8_t>(b).subspan(s.dataOffset,s.sourceBytes);
    if(!pica::imagepack::storageOf(s,tex,st)||unsigned(st)!=unsigned(plan.format)){++bad;std::printf("storage differs f%u\n",f);continue;}
    std::vector<uint8_t> x(plan.outputBytes,0x5a),y(plan.outputBytes,0xa5);
    if(!native::decodeNativeTexture(b,plan,x,false)||!pica::imagepack::pack(s,tex,st,y)){++bad;std::printf("decode/pack failed\n");continue;}
    if(x!=y){++bad;if(bad<5)std::printf("pixels differ f%u %ux%u m%u\n",f,w,h,mips);continue;}
    // The former way, texel by texel (the console's control).
    std::fill(y.begin(),y.end(),0x5a);
    if(!pica::imagepack::pack(s,tex,st,y,false)||x!=y){++bad;if(bad<5)std::printf("texel by texel differs f%u %ux%u m%u\n",f,w,h,mips);continue;}
    // An I8 image's one channel alone: every texel's byte once. No other
    // format is taken for it.
    const std::size_t texels=pica::imagebank::storedBytes(pica::imagebank::Stored::l8,s.width,s.height,s.mipCount);
    std::vector<uint8_t> z(texels+1,0xa5);
    bool once=pica::imagepack::pack(s,tex,pica::imagebank::Stored::l8,std::span(z).first(texels))==(f==1)&&z.back()==0xa5;
    if(f==1)for(std::size_t i=0;i<texels;++i)once&=x[2*i]==z[i]&&x[2*i+1]==z[i];
    if(!once){++bad;if(bad<5)std::printf("one channel differs f%u %ux%u m%u\n",f,w,h,mips);continue;}
    ++packed;intensity+=f==1;
  }
  std::printf("PASS image shapes, keys and packers: %u images as the GX decoder (%u packed byte-identical, %u indexed CI4/CI8 through their palette, %u I8 also as one byte a texel), %u refused by both\n",checked,packed,indexedPacked,intensity,refusedBoth);
  assert(bad==0&&checked>5000&&packed>3000&&indexedPacked>1000&&intensity>500);
}
// The reader thread: what a picture asks for is read when `turn` lets it, and
// nothing is read inside a picture, whatever the card does.
void besideThePictures(const std::vector<std::uint8_t>& file,const auto& image){
  namespace ib=pica::imagebank;
  static bool out,bad,turning;static unsigned reads,inPicture;
  auto card=imagebankwrite::sourceOf(file);
  card.read=[](void* context,std::uint32_t offset,void* to,std::size_t count){
    ++(turning?reads:inPicture);
    if(out||bad)return false;
    std::memcpy(to,static_cast<const std::vector<std::uint8_t>*>(context)->data()+offset,count);return true;
  };
  card.damaged=[](void*){return bad;};
  ib::testReader.on=true;ib::testReader.asked=0;
  const auto turn=[]{turning=true;ib::testReader.turn();turning=false;};
  {
    // The reader starts with the bank, not at the first image: its switch file takes 40 ms.
    ib::Bank bank;assert(bank.open(card)==ib::Bank::Status::ready&&ib::testReader.asked==1);
    inPicture=0;
    // Two images of one chunk and one of the next.
    ib::Record first,beside,next;std::span<const std::uint8_t> pixels[3];
    const auto look=[&](unsigned n,ib::Record& r,unsigned to){const auto [key,texels]=image(n);assert(bank.find(key,r));pixels[to]=texels;};
    look(0,first,0);
    std::vector<std::uint8_t> got(64u<<10); // As large as a chunk of several images may be here.
    unsigned n=1;look(n++,beside,1);assert(beside.chunk==first.chunk);
    do look(n++,next,2);while(next.chunk==first.chunk||next.bytes>got.size());
    const auto right=[&](const ib::Record& r,unsigned to){return bank.prefetch(r)&&bank.fetch(r,got.data())&&std::equal(pixels[to].begin(),pixels[to].end(),got.begin());};
    // Left out until the chunk is there, asked for once, and then the others of the chunk too.
    assert(!bank.prefetch(first)&&!bank.prefetch(first)&&!bank.prefetch(next)&&!reads);
    turn();turn();
    assert(right(first,0)&&right(beside,1)&&reads==1&&!inPicture&&bank.statistics().chunkReads==1);
    // The card is out, for as long as it likes: every picture goes on without the
    // image, and with those that are there.
    out=true;
    for(unsigned picture=0;picture<50;++picture){assert(!bank.prefetch(next)&&right(first,0));turn();}
    assert(reads==51);
    out=false;
    assert(!bank.prefetch(next));turn();assert(right(next,2)&&!inPicture);
    // A read that failed for one image does not send another one to the card in its picture.
    out=true;assert(!bank.prefetch(first));turn();out=false;
    ib::Record other;look(n,other,1);while(other.chunk==first.chunk||other.chunk==next.chunk||other.bytes>got.size())look(++n,other,1);
    assert(!bank.prefetch(other));turn();assert(right(other,1)&&!inPicture);
    assert(!bank.prefetch(next));turn();assert(right(next,2)&&!bank.prefetch(first));turn();assert(right(first,0)&&!inPicture);
    // A damaged chunk is refused, and the card asked for it again two seconds later.
    const auto before=reads;
    bad=true;assert(!bank.prefetch(next));turn();
    for(unsigned picture=0;picture<50;++picture){assert(bank.prefetch(next)&&!bank.fetch(next,got.data()));turn();}
    assert(reads==before+1&&right(first,0));
    ib::testReader.later+=2'000'000;
    assert(!bank.prefetch(next));turn();assert(bank.prefetch(next)&&!bank.fetch(next,got.data())&&reads==before+2);
    bad=false; // A good copy of the file.
    assert(bank.prefetch(next)&&!bank.fetch(next,got.data()));
    ib::testReader.later+=2'000'000;
    assert(!bank.prefetch(next));turn();assert(right(next,2)&&!bank.prefetch(first));turn();
    assert(right(first,0)&&!bank.prefetch(next)&&!inPicture); // It is a chunk like the others again.
    // The bank closes while the reader still has its memory.
  }
  turn();
  assert(!inPicture);
  ib::testReader={};
  std::puts("PASS image bank beside the pictures: one read a chunk, none inside a picture with the card out or a chunk damaged, asked again until it is there");
}
void bankRoundTrip(){
  namespace ib=pica::imagebank;
  std::mt19937 rng(5);
  imagebankwrite::Entries entries;std::vector<imagebankwrite::Image> images;
  for(unsigned i=0;i<40;++i){
    imagebankwrite::Image im;im.group="/res/file"+std::to_string(i/7);im.path=im.group+":"+std::to_string(i);
    ib::Key k{};k.imageHash=(std::uint64_t(rng())<<32)|rng();k.gxFormat=14;k.mipCount=1;
    k.width=std::uint16_t(i==13?512:8u<<(rng()%5));k.height=std::uint16_t(i==13?512:8u<<(rng()%5));
    const auto stored=ib::Stored(rng()%5);
    im.pixels.resize(ib::storedBytes(stored,k.width,k.height,1));for(auto& b:im.pixels)b=std::uint8_t(rng());
    entries[k]={k,stored,images.size(),std::uint32_t(im.pixels.size())};images.push_back(std::move(im));
  }
  std::vector<std::uint8_t> file;imagebankwrite::Layout layout;
  assert(imagebankwrite::write(entries,images,64u<<10,file,layout));
  // A chunk lies in as few of data.twilight's blocks as it can.
  for(std::size_t c=0;c<layout.chunks;++c){
    const std::size_t row=ib::headerBytes+40*ib::recordBytes+c*ib::chunkBytes,block=128u<<10;
    std::uint64_t at=0;std::uint32_t bytes=0;for(int n=0;n<8;++n)at|=std::uint64_t(file[row+n])<<(8*n);for(int n=0;n<4;++n)bytes|=std::uint32_t(file[row+8+n])<<(8*n);
    assert((at+bytes-1)/block-at/block==(bytes-1)/block);
  }
  ib::Bank bank;assert(bank.open(imagebankwrite::sourceOf(file))==ib::Bank::Status::ready&&bank.recordCount()==40);
  // Images in file order: each group's chunk read once, the rest from memory.
  std::vector<const imagebankwrite::Entry*> order;for(const auto& [k,e]:entries)order.push_back(&e);
  std::sort(order.begin(),order.end(),[](auto a,auto b){return a->image<b->image;});
  for(const auto* e:order){
    ib::Record r;assert(bank.find(e->key,r)&&r.stored==e->stored&&r.bytes==e->bytes);
    std::vector<std::uint8_t> got(r.bytes);assert(bank.fetch(r,got.data()));
    assert(!std::memcmp(got.data(),images[e->image].pixels.data(),r.bytes));
  }
  const auto& st=bank.statistics();
  assert(st.fetched==40&&st.chunkReads+st.directReads==layout.chunks&&st.directReads==1&&st.fromWindow==40-layout.chunks);
  ib::Key absent=order[0]->key;absent.imageHash^=1;ib::Record r;assert(!bank.find(absent,r));
  bank.close();
  // Damage: another version, a changed index byte, a cut file, a wrong magic.
  auto damaged=[&](std::vector<std::uint8_t> b,ib::Bank::Status expect){
    ib::Bank d;const auto s=d.open(imagebankwrite::sourceOf(b));assert(s==expect&&!d.ready());
  };
  {auto b=file;b[8]=2;std::memset(b.data()+60,0,4);const auto c=ib::crc32(0,b.data(),64);for(int n=0;n<4;++n)b[60+n]=std::uint8_t(c>>(8*n));
   damaged(b,ib::Bank::Status::version);}
  {auto b=file;b[64+3]^=1;damaged(b,ib::Bank::Status::malformed);}
  {auto b=file;b.resize(b.size()-64);damaged(b,ib::Bank::Status::malformed);}
  {auto b=file;b[0]='X';damaged(b,ib::Bank::Status::malformed);}
  {ib::Bank d;assert(d.open({})==ib::Bank::Status::missing);}
  // A card that fails: the open and the fetch say so, and the next one works.
  static bool failing;
  auto flaky=imagebankwrite::sourceOf(file);
  flaky.read=[](void* context,std::uint32_t offset,void* out,std::size_t count){
    if(failing)return false;
    std::memcpy(out,static_cast<const std::vector<std::uint8_t>*>(context)->data()+offset,count);return true;
  };
  {ib::Bank d;failing=true;assert(d.open(flaky)==ib::Bank::Status::ioError&&!d.ready());
   failing=false;assert(d.open(flaky)==ib::Bank::Status::ready);
   assert(d.find(order[0]->key,r));std::vector<std::uint8_t> got(r.bytes);
   failing=true;assert(!d.fetch(r,got.data())&&d.statistics().failedReads==1);
   failing=false;assert(d.fetch(r,got.data())&&!std::memcmp(got.data(),images[order[0]->image].pixels.data(),r.bytes));}
  std::printf("PASS image bank: 40 images in %zu chunks read back byte-identical (%lu chunk reads, 1 direct, %lu from memory), "
              "other version, damaged index, cut file, wrong magic and a failing card refused\n",layout.chunks,st.chunkReads,st.fromWindow);
  besideThePictures(file,[&](unsigned n){const auto& e=*order[n];const auto& p=images[e.image].pixels;return std::pair{e.key,std::span<const std::uint8_t>(p)};});
}
}
int main(){
  directTiles();halfLevels();quadParts();
  decoderEquivalence();
  bankRoundTrip();
  return 0;
}
