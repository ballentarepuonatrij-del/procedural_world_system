#include "planet/footing.hpp"
#include "planet/snow.hpp"

namespace planet {
void FootingSurface::add(Vec3 a,Vec3 b,Vec3 c,Vec3 snowDepths) {
    constexpr int half=count*cell/2;
    const double x0=std::min({a.x,b.x,c.x}),x1=std::max({a.x,b.x,c.x});
    const double z0=std::min({a.z,b.z,c.z}),z1=std::max({a.z,b.z,c.z});
    if(x1< -half || x0>=half || z1< -half || z0>=half) return;
    const auto index=[](double v){return clamp(static_cast<int>(std::floor(v/cell))+count/2,0,count-1);};
    for(int z=index(z0);z<=index(z1);++z) for(int x=index(x0);x<=index(x1);++x)
        bins_[z*count+x].push_back({a,b,c,snowDepths});
}
std::optional<FootingHit> FootingSurface::sample(Vec3 p) const {
    const int x=static_cast<int>(std::floor(p.x/cell))+count/2,z=static_cast<int>(std::floor(p.z/cell))+count/2;
    if(x<0 || x>=count || z<0 || z>=count) return {};
    std::optional<FootingHit> best;
    for(const auto& t:bins_[z*count+x]) {
        const auto b=t.b-t.a,c=t.c-t.a,d=p-t.a;
        const double det=b.x*c.z-c.x*b.z;if(std::abs(det)<1e-12) continue;
        const double u=(d.x*c.z-c.x*d.z)/det,v=(b.x*d.z-d.x*b.z)/det;
        if(u< -1e-9 || v< -1e-9 || u+v>1.000000001) continue;
        const double y=t.a.y+u*b.y+v*c.y;
        if(!best || std::abs(p.y-y)<std::abs(p.y-best->top)) {
            const double snow=(1-u-v)*t.snow.x+u*t.snow.y+v*t.snow.z;
            best=FootingHit{y,Snow::bootPenetration(snow)};
        }
    }
    return best;
}
std::optional<double> FootingSurface::height(Vec3 p) const {
    if(const auto hit=sample(p)) return hit->top;
    return {};
}
}
