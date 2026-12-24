#pragma once
// The index of model instances (native/instance_hints.hpp) against a plain
// walk: random binds, frees and searches, first with few instances in a set,
// then with forty addresses that share one.
void instanceIndex(){
    struct Slot {const void* key{};};
    std::array<Slot,512> slots{};unsigned used=0;
    const auto idOf=[](const Slot& s){return s.key;};
    const auto live=[&]{return std::span<Slot>(slots.data(),used);};
    auto& trial=instance_hints::trial;const auto before=trial;trial={};
    instance_hints::Index index;std::minstd_rand random(7);
    std::vector<const void*> keys;std::size_t bound=0,most=0;
    const auto address=[](unsigned n){return reinterpret_cast<const void*>(std::uintptr_t(0x08100000u+n*4u));};
    const auto walk=[&](const void* key){for(auto& s:live())if(s.key==key)return &s;return static_cast<Slot*>(nullptr);};
    const auto toggle=[&](const void* key){
        if(auto* s=walk(key)){s->key=nullptr;--bound;while(used&&!slots[used-1].key)--used;return;}
        if(bound==most)return;
        Slot* s=nullptr;for(auto& slot:live())if(!slot.key){s=&slot;break;}
        if(!s)s=&slots[used++];
        s->key=key;++bound;index.remember(live(),key,unsigned(s-slots.data()),idOf);
    };
    const auto look=[&](unsigned mode,const void* key){trial.mode=mode;return index.find(live(),key,idOf);};
    const auto run=[&](unsigned rounds){
        std::uint64_t found=0;
        for(unsigned n=0;n<rounds;++n){
            toggle(keys[random()%keys.size()]);
            for(unsigned q=0;q<4;++q){
                const void* key=keys[random()%keys.size()];Slot* const s=walk(key);
                assert(look(1,key)==s&&look(2,key)==s&&look(0,key)==s);found+=s!=nullptr;
            }
        }
        return found;
    };
    // A hundred of 2,000 addresses: no set ever holds more than eight, however
    // many came and went, so every one is found without a walk.
    for(unsigned n=0;n<2000;++n)keys.push_back(address(n*7));
    most=100;auto found=run(60000);
    assert(found>10000&&trial.checked==found&&trial.hits==2*found&&!trial.wrong);
    // Forty addresses of one set beside them: what a set had no place for is
    // found by the walk, and it is only that set that walks.
    const auto setOf=[](const void* key){return std::uint32_t(reinterpret_cast<std::uintptr_t>(key)>>2)*2654435769u>>25;};
    std::vector<const void*> crowd;
    for(unsigned n=20000;crowd.size()<40;++n)if(setOf(address(n))==5)crowd.push_back(address(n));
    for(unsigned n=0;n<12;++n)for(const auto key:crowd)keys.push_back(key);
    most=300;trial={};found=run(60000);
    assert(trial.checked==found&&trial.hits<2*found&&trial.hits>found&&!trial.wrong);
    assert(!look(1,nullptr)&&!look(1,address(1)));
    // An index that knows nothing of a slot says "not here", and the check of
    // the diagnostic builds tells.
    instance_hints::Index none;trial={};trial.mode=2;assert(none.find(live(),slots[used-1].key,idOf)==&slots[used-1]&&trial.wrong==1);
    trial=before;
    std::puts("PASS instance index: 120,000 random binds and frees, every search as a walk of all slots, no walk while a set has room for its instances");
}
