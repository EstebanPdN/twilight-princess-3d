#include "prefetch.hpp"
#include <cassert>
#include <cstdio>
using namespace dusk::pica;

int main(){
    static_assert(prefetch::maxBytes * prefetch::capacity <= 1024u*1024);
    SourceIdentity id{};
    assert(!prefetch::candidate(id));
    for(auto value : prefetch::lateModels){
        for(unsigned n=0;n<8;++n) id.sha256[n]=std::uint8_t(value>>(56-8*n));
        id.bytes=0;
        assert(!prefetch::candidate(id));
        id.bytes=1024;
        assert(prefetch::candidate(id));
        id.sha256[0]^=1;
        assert(!prefetch::candidate(id));
    }
    puts("PASS prefetch selection and speculative byte limit");
}
