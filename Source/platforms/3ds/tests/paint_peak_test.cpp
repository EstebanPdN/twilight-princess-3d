#include "paint_peak.hpp"
#include <cassert>
#include <cstring>
#include <cstdio>
int main(){
    dusk::native::paint::Picture p;
    p.note(false,"disabled",70);
    p.packet(&p,5);
    assert(!p.scene.name&&p.lists.count==0&&p.packets.count==0);
    p.start(true);
    static const char a[]="A",b[]="B",c[]="C",d[]="D";
    p.note(true,a,4);
    p.note(false,b,12);
    p.note(true,c,230);
    p.note(true,d,13);
    p.note(false,b,8);
    assert(std::strcmp(p.overlay.name,"C")==0&&p.overlay.ticks==230);
    assert(std::strcmp(p.scene.name,"B")==0&&p.scene.ticks==12);
    // Every call summed by its label: B twice.
    assert(p.lists.count==4&&p.lists.name[1]==b&&p.lists.ticks[1]==20&&p.lists.calls[1]==2&&p.lists.ticks[2]==230);
    int x=0,y=0;p.packet(&x,7);p.packet(&y,3);p.packet(&x,5);
    assert(p.packets.count==2&&p.packets.type[0]==&x&&p.packets.ticks[0]==12&&p.packets.calls[0]==2&&p.packets.ticks[1]==3);
    // A full table counts the rest in `other`.
    static char names[60];
    for(unsigned i=0;i<60;++i)p.note(false,names+i,1);
    assert(p.lists.count==dusk::native::paint::Lists::capacity&&p.lists.other==60-(dusk::native::paint::Lists::capacity-4));
    p.start(false);
    assert(!p.scene.name&&!p.overlay.name&&!p.overlay.ticks&&p.lists.count==0&&p.lists.other==0&&p.packets.count==0);
    std::puts("PASS main painter peaks isolated per picture and category; every list and unowned packet type summed per picture");
}
