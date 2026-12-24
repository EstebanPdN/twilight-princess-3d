#pragma once
#include <cstddef>
#include <cstring>

namespace dusk::native {
// Slot zero is the empty order in a named cut table. A staff lookup
// alone can also succeed after an event has entered its END state.
template<class Handler,std::size_t N>
bool orderedCut(unsigned order,const Handler (&table)[N]){
    return order>0 && order<N && table[order]!=nullptr;
}

template<class Handler,std::size_t N>
unsigned namedCut(const char* active,bool leaving,const char* const (&names)[N],
                  const Handler (&table)[N]){
    if(leaving||!active||!*active)return 0;
    for(unsigned i=1;i<N;++i)
        if(names[i]&&table[i]!=nullptr&&!std::strcmp(active,names[i]))return i;
    return 0;
}
}
