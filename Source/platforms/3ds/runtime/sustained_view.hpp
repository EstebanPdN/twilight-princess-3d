#pragma once
#include "tour_route.hpp"

namespace dusk::native::route {
// A single synchronous SD read during a turn can dominate a sector's
// average interval. Choose where to dwell by the median work instead.
// Keep every interval in frames.csv and the peak separately in sweep.csv.
// A fixed camera can spend the entire turn in one sector. Store only the
// latest 64 observations per sector, never allocate in gameplay.
struct SustainedView {
    static constexpr unsigned capacity=64;
    struct Sector {
        float values[capacity]{};
        unsigned valid{};
        float peak{};
        float median()const{
            const unsigned count=std::min(valid,capacity);
            if(!count)return 0;
            float sorted[capacity];
            std::copy_n(values,count,sorted);
            std::sort(sorted,sorted+count);
            return (sorted[(count-1)/2]+sorted[count/2])*.5f;
        }
    } sectors[YawBuckets::count]{};
    void clear(){for(auto& sector:sectors){sector.valid=0;sector.peak=0;}}
    void add(int angle,float interval,float exec,float gpu){
        auto& s=sectors[YawBuckets::bucketOf(angle)];
        if(std::isfinite(interval))s.peak=std::max(s.peak,interval);
        if(!std::isfinite(exec)||!std::isfinite(gpu)||exec<0||gpu<=0)return;
        s.values[s.valid++%capacity]=std::max(exec,gpu);
    }
    int worst(unsigned least=4)const{
        float highest=-1;
        int result=-1;
        for(unsigned n=0;n<YawBuckets::count;++n)if(sectors[n].valid>=least){
            const auto score=sectors[n].median();
            if(score>highest){result=int(n);highest=score;}
        }
        return result;
    }
};
}
