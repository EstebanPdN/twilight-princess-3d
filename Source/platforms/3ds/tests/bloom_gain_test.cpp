#define DUSK_TEST_BLOOM_STACK 1
#include "../runtime/native_bloom.hpp"
#include <cassert>
#include <cmath>
int main(){
    using namespace dusk::native;
    double last=0;
    for(unsigned r=0;r<256;++r){
        double f=std::floor(255*std::pow(16.*r/255.,.2)/8)*8/255;
        const auto weights=bloomWeights[r];
        const unsigned sum=weights[0]+weights[1]+weights[2];
        assert(weights[0]<=weights[1]&&weights[1]<=weights[2]&&weights[2]-weights[0]<=1);
        assert(std::abs(sum/255.-f)<1e-9);
        for(unsigned x=0;x<=255;++x){
            double a=x/255.,b=a;
            double levels[5]{};
            double reference[5]{};
            for(int i=0;i<5;++i){
                levels[i]=a=std::fmin(1.,(a*weights[0]+a*weights[1]+a*weights[2])/255);
                reference[i]=b=std::fmin(1.,b*f);
            }
            for(int i=4;i>0;--i){
                a=std::fmin(1.,levels[i-1]+a*bloomLevels[4-i]/255);
                b=std::fmin(1.,reference[i-1]+b*std::floor(255*std::pow(.25,1./(i+1)))/255.);
            }
            assert(std::abs(a-b)<1e-9);
        }
        double expected=f;
        for(int i=5;i>1;--i)
            expected=f*(1+expected*std::floor(255*std::pow(.25,1./i))/255.);
        const auto entry=bloomGains[r];
        const double got=4.*entry.multiplier*entry.factor/255.;
        assert(entry.factor==1||entry.factor==2||entry.factor==4);
        assert(std::abs(got-expected)<=2.*entry.factor/255.+1e-6);
        assert(got>=last);last=got;
    }
    assert(bloomGains[0].multiplier==0);
}
