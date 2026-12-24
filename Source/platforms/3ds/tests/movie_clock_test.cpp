#include "../runtime/movie_clock.hpp"
#include <cassert>

int main(){
    using namespace dusk::native::movie;
    DeviceTimeline t;
    t.observe(0,0,true);
    t.publish(803,20);t.publish(803,21);t.publish(804,22);
    t.observe(804,20,true);
    assert(t.compared==1&&t.missing==1&&t.soundAhead==1&&!t.videoAhead);
    t.observe(805,24,true);
    t.observe(805,2,false);
    assert(t.compared==2&&t.videoAhead==2&&t.pending==1&&t.soundAhead==1);
    t.publish(811,56);t.observe(804,22,true);
    assert(t.missing==2&&t.compared==2);
    MovieDeadline d;
    assert(d.interval(2)==2);
    d.update(19,19,41,true);assert(d.interval(2)==2);
    d.update(19,20,41,false);assert(d.interval(2)==2);
    d.update(19,20,41,true);
    assert(d.interval(3)==3&&d.interval(2)==1&&d.interval(2)==2);
    d.update(40,41,41,true);assert(d.interval(2)==2&&d.adjustments==1);
}
