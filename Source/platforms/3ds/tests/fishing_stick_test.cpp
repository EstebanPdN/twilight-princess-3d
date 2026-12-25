// The Circle Pad as the rod (runtime/fishing_stick.hpp).
#include "../runtime/fishing_stick.hpp"
#include <cstdio>
#include <cstdlib>
using namespace dusk::native::fishing;
static int checks;
#define CHECK(x) do{++checks;if(!(x)){std::printf("line %d: %s\n",__LINE__,#x);return 1;}}while(0)
int main() {
    CHECK(scale(0)==0);CHECK(scale(18)==0);CHECK(scale(-18)==0);
    CHECK(scale(156)==1);CHECK(scale(-156)==-1);CHECK(scale(400)==1);CHECK(scale(-400)==-1);
    for(int n=1;n<=200;++n){CHECK(scale(n)>=scale(n-1));CHECK(scale(-n)==-scale(n));}
    // `none` leaves the C-Stick as it is, wherever the pad is.
    for(int x=-10;x<=10;++x)for(int y=-10;y<=10;++y){
        Rod rod;const Stick c{.25f,-.5f},pad{x*.1f,y*.1f};
        const Stick out=rod.take(Use::none,c,pad);
        CHECK(out.x==c.x&&out.y==c.y&&!rod.pulled);
    }
    // A pad at rest leaves it as well.
    for(const Use use:{Use::pull,Use::fight}){
        Rod rod;const Stick out=rod.take(use,{.5f,-.7f},{});
        CHECK(out.x==.5f&&out.y==-.7f&&!rod.pulled);
    }
    {   // Sideways or up only turns Link.
        Rod rod;
        CHECK(rod.take(Use::pull,{},{1,0}).y==0);
        CHECK(rod.take(Use::pull,{},{.9f,-.4f}).y==0);
        CHECK(rod.take(Use::pull,{},{0,1}).y==0);
        CHECK(rod.take(Use::pull,{},{0,-.2f}).y==0);
    }
    {   // Down pulls, a slide to the side keeps it, back up lets go.
        Rod rod;
        CHECK(rod.take(Use::pull,{},{0,-1}).y==-1);
        const Stick slid=rod.take(Use::pull,{},{.9f,-.3f});
        CHECK(slid.y==-.3f&&slid.x==0);
        CHECK(rod.take(Use::pull,{},{.9f,-.05f}).y==0);
        CHECK(!rod.pulled);
        CHECK(rod.take(Use::pull,{},{.9f,-.3f}).y==0);
    }
    {   // The stronger of both sticks counts.
        Rod rod;
        CHECK(rod.take(Use::pull,{0,-1},{0,-.5f}).y==-1);
        CHECK(rod.take(Use::pull,{0,-.4f},{0,-.5f}).y==-.5f);
    }
    {   // A fight: down pulls from any side, and the sides lead the fish.
        Rod rod;
        const Stick out=rod.take(Use::fight,{},{-.8f,-.3f});
        CHECK(out.x==-.8f&&out.y==-.3f);
        CHECK(rod.take(Use::fight,{1,0},{-.8f,-.3f}).x==1);
        CHECK(rod.take(Use::fight,{},{.8f,0}).x==0);
    }
    {   // Leaving the pose forgets the pull.
        Rod rod;rod.take(Use::pull,{},{0,-1});rod.take(Use::none,{},{0,-1});CHECK(!rod.pulled);
    }
    std::printf("Fishing stick: %d checks passed\n",checks);
}
