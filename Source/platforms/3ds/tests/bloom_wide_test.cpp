// The glow of three small blurs (native_bloom.hpp) against the original's five:
// weights and total gain, even patches in the PICA's arithmetic, small lamps on
// a dark picture, and the two eyes of a stereo pair.
#include "../runtime/native_bloom.hpp"
#include "../runtime/stereo_math.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <utility>
#include <vector>
using namespace dusk::native;
namespace {
// One channel in 0..1, in frame memory order: columns are the screen's rows.
struct Image {
    unsigned columns,rows;
    std::vector<double> data;
    Image(unsigned c,unsigned r):columns(c),rows(r),data(std::size_t(c)*r){}
    double texel(int c,int r)const{return data[std::size_t(std::clamp(r,0,int(rows)-1))*columns+std::clamp(c,0,int(columns)-1)];}
    double sample(double s,double t)const{
        const double x=s*columns-.5,y=t*rows-.5;
        const int c=int(std::floor(x)),r=int(std::floor(y));
        const double u=x-c,v=y-r;
        return (texel(c,r)*(1-u)+texel(c+1,r)*u)*(1-v)+(texel(c,r+1)*(1-u)+texel(c+1,r+1)*u)*v;
    }
    double peak()const{return *std::max_element(data.begin(),data.end());}
};
template<class F> Image render(unsigned columns,unsigned rows,F pixel){
    Image out(columns,rows);
    for(unsigned r=0;r<rows;++r)for(unsigned c=0;c<columns;++c)
        out.data[std::size_t(r)*columns+c]=pixel((c+.5)/columns,(r+.5)/rows);
    return out;
}
// Measured on the console: the texture filter drops the fraction, combiners and blender round.
double cut(double x){return std::floor(std::clamp(x,0.,1.)*255+1e-6)/255;}
double nearest(double x){return std::floor(std::clamp(x,0.,1.)*255+.5)/255;}
struct Setting {unsigned point,size,ratio;};
struct Glow {Image picture;double peak;}; // finished glow and the brightest pixel of any level
Image finish(const Image& glow,double (*read)(double)){
    return render(240,400,[&](double s,double t){return nearest(read(glow.sample(s,t))*128/255);});
}
Glow ours(const Image& frame,const Setting& set){
    const double point=bloomPoint(set.point)/255.;
    const Image bright=render(64,128,[&](double s,double t){
        const double v=cut(frame.sample(s,t));
        return nearest(v*std::max(v-point,0.));
    });
    const auto& weight=bloomBlurs[set.ratio];
    double peak=bright.peak();
    const auto blur=[&](const Image& source,unsigned n,unsigned w){
        const auto taps=bloomBlurTaps(n,set.size);
        Image out=render(bloomBlurSizes[n][0],bloomBlurSizes[n][1],[&](double s,double t){
            double sum=0;
            for(const auto& tap:taps)sum=nearest(cut(source.sample(s+tap[0],t+tap[1]))*w/255+sum);
            return sum;
        });
        peak=std::max(peak,out.peak());
        return out;
    };
    const Image first=blur(bright,0,weight.first),middle=blur(first,1,weight.wide),widest=blur(middle,2,weight.wide);
    const Image sum=render(first.columns,first.rows,[&](double s,double t){
        return nearest(first.sample(s,t)+nearest(cut(widest.sample(s,t))*bloomLevels[3]/255));
    });
    return {finish(sum,cut),std::max(peak,sum.peak())};
}
// bloom_c::draw2 of the desktop build: threshold at half size, a quarter-size
// copy, five blurs of eight taps, each added to the next larger one.
Glow original(const Image& frame,const Setting& set){
    const Image half=render(120,200,[&](double s,double t){
        const double v=frame.sample(s,t);
        return nearest(v*std::max(v-set.point/255.,0.));
    });
    Image source=render(60,100,[&](double s,double t){return nearest(half.sample(s,t));});
    constexpr unsigned columns[]{60,30,15,7,3},rows[]{100,50,25,12,6};
    const double weight=std::floor(255*std::pow(set.ratio*16/255.,.2)/8)/255,radius=set.size*(448/240.)/6400;
    std::vector<Image> levels;
    double peak=half.peak();
    for(unsigned n=0;n<5;++n){
        if(n)source=render(columns[n],rows[n],[&](double s,double t){return nearest(levels.back().sample(s,t));});
        levels.push_back(render(columns[n],rows[n],[&](double s,double t){
            double sum=0;
            for(unsigned i=0;i<8;++i){
                const double angle=i*std::atan(1.);
                sum=std::min(1.,sum+source.sample(s+radius*std::sin(angle),t+radius*std::cos(angle))*weight);
            }
            return nearest(sum);
        }));
        peak=std::max(peak,levels.back().peak());
    }
    Image low=levels[4];
    for(int n=3;n>=0;--n)
        low=render(columns[n],rows[n],[&](double s,double t){
            return nearest(levels[n].sample(s,t)+low.sample(s,t)*std::floor(255*std::pow(.25,1./(n+2)))/255);
        });
    return {finish(low,+[](double x){return x;}),std::max(peak,low.peak())};
}
// Light of a finished glow and the radius that holds half of it, in screen pixels.
std::pair<double,double> measure(const Image& glow){
    double light=0,c=0,r=0;
    for(unsigned y=0;y<glow.rows;++y)for(unsigned x=0;x<glow.columns;++x){
        const double v=glow.texel(int(x),int(y));light+=v;c+=v*x;r+=v*y;
    }
    if(light<=0)return {0,0};
    c/=light;r/=light;
    std::vector<double> rings(512);
    for(unsigned y=0;y<glow.rows;++y)for(unsigned x=0;x<glow.columns;++x)
        rings[std::size_t(std::hypot(x-c,y-r))]+=glow.texel(int(x),int(y));
    double sum=0;
    for(unsigned n=0;n<rings.size();++n){
        if(sum+rings[n]>=light/2)return {light,n+(light/2-sum)/rings[n]};
        sum+=rings[n];
    }
    return {light,double(rings.size())};
}
void weights(){
    double worst=0;
    BloomBlur last{};
    for(unsigned ratio=0;ratio<256;++ratio){
        const double g=std::floor(255*std::pow(16.*ratio/255.,.2)/8)*8/255;
        double total=g;
        for(int i=5;i>1;--i)total=g*(1+total*std::floor(255*std::pow(.25,1./i))/255);
        const auto w=bloomBlurs[ratio];
        assert(w.first>=last.first&&w.wide>=last.wide); // no weight went over 255
        last=w;
        const double first=3*w.first/255.,wide=3*w.wide/255.;
        assert(std::abs(first-g)<=1.5/255+1e-9);
        const double got=first*(1+wide*wide*bloomLevels[3]/255);
        if(ratio)worst=std::max(worst,std::abs(got/total-1));
        else assert(!w.first&&!w.wide);
    }
    std::printf("total gain of an even patch: at most %.2f %% from the original's\n",worst*100);
    assert(worst<.015);
}
// The settings the game asks for (point, size, ratio), one of each kind of area.
constexpr Setting game[]{{128,64,128},{64,96,110},{100,64,96},{140,45,160},{95,89,90},{45,70,115},{45,100,135},{160,48,200},{64,80,64}};
void evenPatches(){
    double sum=0,size=0,worst=0;unsigned count=0;
    for(const auto& set:game)for(unsigned grey=0;grey<256;grey+=5){
        Image frame(8,8);
        std::fill(frame.data.begin(),frame.data.end(),grey/255.);
        const double a=ours(frame,set).picture.texel(120,200)*255,b=original(frame,set).picture.texel(120,200)*255;
        if(grey+8<=set.point)assert(a==0); // nothing glows under the threshold
        if(b<=.5)continue;
        sum+=a-b;size+=std::abs(a-b);worst=std::max(worst,std::abs(a-b));++count;
    }
    std::printf("even patches: %+.2f levels on average, %.2f in size, %.0f at most\n",sum/count,size/count,worst);
    assert(std::abs(sum/count)<2.5&&size/count<2.5&&worst<=16);
}
// White lamps on black at sixteen places. The 32x64 blur alone gave half the
// light of an 8-pixel lamp, a third of a 24-pixel one's, and 0.4 to 0.5 of the reach:
// its gain in the bright pass cut every lamp off at a quarter of its light.
void lamps(){
    for(unsigned size:{4u,8u,24u}){
        double least=1e9,most=0,shortest=1e9,longest=0,reaches=0,blink=0,blinkOriginal=0;
        for(const auto& set:game){
            constexpr unsigned places=16;
            double light=0,reach=0,sum[2]{},squares[2]{};
            for(unsigned n=0;n<places;++n){
                Image frame(240,400);
                const unsigned c=100+n%5,r=180+n;
                for(unsigned y=0;y<size;++y)for(unsigned x=0;x<size;++x)frame.data[(r+y)*240+c+x]=1;
                const auto a=ours(frame,set),b=original(frame,set);
                const auto [lightA,reachA]=measure(a.picture);
                const auto [lightB,reachB]=measure(b.picture);
                assert(lightB>0);
                light+=lightA/lightB/places;reach+=reachA/reachB/places;
                sum[0]+=lightA;squares[0]+=lightA*lightA;sum[1]+=lightB;squares[1]+=lightB*lightB;
                if(size==8)assert(b.peak<1&&a.peak<=b.peak+.1); // nothing is cut off
            }
            least=std::min(least,light);most=std::max(most,light);
            shortest=std::min(shortest,reach);longest=std::max(longest,reach);reaches+=reach/std::size(game);
            blink+=std::sqrt(std::max(places*squares[0]/(sum[0]*sum[0])-1,0.))/std::size(game);
            blinkOriginal+=std::sqrt(std::max(places*squares[1]/(sum[1]*sum[1])-1,0.))/std::size(game);
        }
        std::printf("lamps of %u pixels: %.2f to %.2f of the original's light, %.2f to %.2f of its reach (%.2f on average);"
                    " their light varies by %.2f from place to place, the original's by %.2f\n",
                    size,least,most,shortest,longest,reaches,blink,blinkOriginal);
        assert(least>.7&&most<1.25&&shortest>.7&&longest<1.6&&reaches>.85&&reaches<1.25);
        assert(blink<blinkOriginal+.05);
    }
}
// A small lamp must keep its light as it moves: every pixel of a blur's source
// counts the same, on an even or an odd column and row.
void steady(){
    for(unsigned n=0;n<3;++n)for(unsigned size=0;size<256;size+=15){
        const unsigned columns=bloomBlurSizes[n][0],rows=bloomBlurSizes[n][1];
        const auto taps=bloomBlurTaps(n,size);
        for(unsigned c=0;c<2;++c)for(unsigned r=0;r<2;++r){
            Image source(columns*2,rows*2);
            source.data[std::size_t(rows+r)*columns*2+columns+c]=1;
            double light=0;
            for(unsigned y=0;y<rows;++y)for(unsigned x=0;x<columns;++x)
                for(const auto& tap:taps)light+=source.sample((x+.5)/columns+tap[0],(y+.5)/rows+tap[1]);
            assert(std::abs(light-.75)<1e-4); // three taps, a quarter each
        }
    }
}
// A pair holds the left eye's rows after the right eye's: every sample stays in its
// eye and lands where the picture of one eye has it.
void pair(){
    constexpr unsigned sourceRows[]{128,64,32,16};
    for(unsigned pass=0;pass<4;++pass)for(unsigned size=0;size<256;size+=5){
        auto taps=pass<3?bloomBlurTaps(pass,size):std::array<std::array<float,2>,3>{};
        const float offsets[3]{taps[0][1]*.5f,taps[1][1]*.5f,taps[2][1]*.5f};
        const unsigned source=sourceRows[pass],target=pass<3?bloomBlurSizes[pass][1]:64;
        for(unsigned eye=0;eye<2;++eye){
            const stereo::BloomHalf half(eye,source*2,offsets);
            assert(half.count>=2&&half.count<=5);
            for(unsigned row=0;row<target;++row){
                const float t=(row+.5f)/target,both=(eye+t)/2;
                unsigned j=1;
                while(j<half.count&&both>half.knots[j])++j;
                assert(j<half.count);
                const float a=half.knots[j-1],b=half.knots[j];
                for(unsigned n=0;n<3;++n){
                    const float lo=half.sample(a+offsets[n]),hi=half.sample(b+offsets[n]);
                    const float got=(lo+(both-a)/(b-a)*(hi-lo))*2-eye;
                    // One eye's texture is clamped at the centre of its last rows.
                    const float edge=.5f/source;
                    float want=t+taps[n][1];
                    want=eye?std::max(want,edge):std::min(want,1-edge);
                    assert(std::abs(got-want)<1e-6f);
                }
            }
        }
    }
}
}
int main(){
    weights();
    evenPatches();
    lamps();
    steady();
    pair();
}
