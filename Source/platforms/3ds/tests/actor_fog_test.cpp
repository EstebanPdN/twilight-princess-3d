#include "../native/actor_fog.hpp"
#include <cassert>

struct Fake {
    float mStartZ=500,mEndZ=2500;
    struct {unsigned r,g,b;} mColor{12,12,12};
    unsigned mType=2,count=1;
    unsigned getMaterialNum(){return count;}
    Fake* getMaterialNodePointer(unsigned){return this;}
    Fake* getFog(){return this;}
};
int main(){
    dusk::pica::ActorFog trial;
    Fake data,other;
    int keys[2]={};
    trial.requested=true;
    trial.remember(1,keys,&data,31);
    data.mStartZ=0;data.mEndZ=3500;data.mColor={73,76,84};
    trial.remember(1,keys+1,&data,32);
    float start=0,end=3500;unsigned color=0xff544c49;
    auto use=[&](unsigned serial,int* owner,Fake* source,unsigned n=0,unsigned type=2){
        trial.resolve(serial,owner,source,n,type,start,end,color,[](auto...){});
    };
    use(2,keys,&data);
    assert(trial.hits==1&&trial.changed==1&&!trial.applied&&start==0);
    trial.enabled=true;
    use(2,keys+1,&data);use(2,keys,&other);use(2,keys,&data,1);use(3,keys,&data);use(2,keys,&data,0,5);
    assert(trial.incompatible==1&&trial.hits==2&&!trial.applied);
    use(2,keys,&data);
    assert(start==500&&end==2500&&color==0xff0c0c0c&&trial.applied==1);
    assert(data.mStartZ==0&&data.mEndZ==3500&&data.mColor.r==73);
    use(2,keys+1,&data);
    assert(start==0&&end==3500&&color==0xff544c49);
    data.count=513;trial.remember(1,keys,&data,31);use(2,keys,&data);
    assert(trial.full==1&&start==0);
    data.count=1;trial.remember(3,keys,&data,31);use(4,keys+1,&data);
    assert(trial.hits==4&&trial.applied==2);
}
