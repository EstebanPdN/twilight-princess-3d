#pragma once
#include "../runtime/data_file.hpp"
#include <cstddef>
#include <cstdlib>

namespace dusk::pica {
// A small bank of data.twilight, whole in memory.
struct BankBytes {
    BankBytes()=default;
    BankBytes(const BankBytes&)=delete;
    BankBytes& operator=(const BankBytes&)=delete;
    std::byte* data{};std::size_t size{};
    ~BankBytes(){std::free(data);}
    bool open(const char* name){
        const auto entry=dusk::native::data::find(name);
        if(data||entry==dusk::native::data::none)return false;
        size=dusk::native::data::entries()[entry].raw;
        if(!size||size>(1u<<20)||!(data=static_cast<std::byte*>(std::malloc(size))))return false;
        return dusk::native::data::read(entry,0,data,size);
    }
};
}
