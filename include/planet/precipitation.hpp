#pragma once
#include "planet/math.hpp"
#include <vector>

namespace planet {
// Distance to the nearest periodic copy of a particle along one axis.
inline double precipitationOffset(double separation,double span) {
    return separation-span*std::floor(separation/span+.5);
}

struct RainDrop {
    Vec3 offset,velocity; // east, up, north, relative to the observer in metres
    double size,opacity;
    bool large;
};

void sampleRain(std::vector<RainDrop>& drops,std::uint64_t seed,double mmPerHour,double seconds,Vec3 observer,Vec3 wind);
}
