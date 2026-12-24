#include "camera_timeline.hpp"
#include <cassert>

int main(){
    dusk::native::CameraTimeline history;
    int buffers[3]{};
    assert(!history.lookup(buffers).tick);
    for(unsigned f=1;f<=50;++f){
        history.startPicture();
        history.prepare(f-1);
        history.submit(buffers+f%2,f);
        if(f>=4){
            auto m=history.lookup(buffers+(f-1)%2);
            assert(m.picture==f-1 && m.tick==f-3);
        }
    }
    assert(!history.lookup(nullptr).tick&&!history.lookup(buffers+2).tick);
    history.startPicture();history.prepare(52);history.submit(buffers+1,51);
    history.startPicture();history.prepare(54);history.submit(buffers,52);
    history.startPicture();history.submit(buffers+1,53);
    assert(history.lookup(buffers).tick==52);
    assert(history.lookup(buffers+1).tick==54);
    history.startPicture();history.submit(buffers,54);
    assert(history.lookup(buffers).picture==54&&!history.lookup(buffers).tick);
}
