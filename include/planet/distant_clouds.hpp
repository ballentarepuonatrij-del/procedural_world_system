#pragma once
#include "planet/global_weather.hpp"

namespace planet {
double localCloudWeight(double metres);
struct CloudBank {
    Vec3 position,velocity,up;
    double width,thickness,lifetime,phase;
    float alpha,shade;
};
class DistantClouds {
public:
    void update(const World& world,const Weather& weather,const GlobalWeather& global,std::optional<double> forcedWater={});
    void invalidate() {valid_=false;}
    const std::vector<CloudBank>& banks() const {return banks_;}
private:
    std::vector<CloudBank> banks_;
    Vec3 weatherAnchor_{};
    Config config_;
    std::uint64_t step_=0;
    std::optional<double> forced_;
    bool valid_=false,global_=false;
};
}
