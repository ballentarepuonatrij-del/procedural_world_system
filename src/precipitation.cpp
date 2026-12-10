#include "planet/precipitation.hpp"
#include <array>

namespace planet {
void sampleRain(std::vector<RainDrop>& drops,std::uint64_t seed,double rate,double seconds,Vec3 observer,Vec3 wind) {
    drops.clear();
    if(rate<=0) return;

    const double wet=rate/(rate+.35);
    const double largeShare=smoothstep(.6,18.,rate);
    const double fineCount=wet*mix(780.,230.,largeShare);
    const double largeCount=largeShare*(550.+720.*rate/(rate+26.));
    drops.reserve(static_cast<std::size_t>(std::ceil(fineCount)+std::ceil(largeCount)));
    const auto populate=[&](double count,bool large) {
        for(unsigned i=0;i<static_cast<unsigned>(std::ceil(count));++i) {
            const auto id=hash64(seed^(large ? 0x9acd321ULL : 0x8ebe313ULL)^i);
            constexpr std::array<double,5> spans{10.,10.,10.,23.,62.},heights{8.,8.,8.,18.,45.};
            const double span=spans[i%spans.size()],height=heights[i%heights.size()];
            const double size=randomUnit(id+3);
            const double speed=large ? mix(5.8,9.1,size) : mix(1.05,2.4,size);
            const double response=large ? .42+.21*randomUnit(id+4) : .83+.14*randomUnit(id+4);
            // Each drop is born and fades independently. Wind acts over its short
            // lifetime, keeping positions reproducible after a pause or reload.
            const double lifetime=large ? 2.8+1.3*size : 3.8+1.8*size;
            const double cycles=seconds/lifetime+randomUnit(id+5);
            const double age=cycles-std::floor(cycles);
            const Vec3 drift=wind*((age-.5)*lifetime*response);
            const Vec3 delta{precipitationOffset(randomUnit(id)*span+drift.x-observer.x,span),
                             precipitationOffset(randomUnit(id+1)*height-seconds*speed-observer.y,height),
                             precipitationOffset(randomUnit(id+2)*span+drift.z-observer.z,span)};
            const double edge=2*std::max({std::abs(delta.x)/span,std::abs(delta.y)/height,std::abs(delta.z)/span});
            const double opacity=std::min(1.,count-i)*smoothstep(0.,.07,age)*(1-smoothstep(.92,1.,age))*(1-smoothstep(.79,1.,edge));
            if(opacity>.008) drops.push_back({delta,{wind.x*response,-speed,wind.z*response},size,opacity,large});
        }
    };
    populate(fineCount,false);
    populate(largeCount,true);
}
}
