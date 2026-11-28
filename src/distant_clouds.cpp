#include "planet/distant_clouds.hpp"

namespace planet {
double localCloudWeight(double metres) {return 1-smoothstep(6500,11000,metres);}
void DistantClouds::update(const World& world,const Weather& weather,const GlobalWeather& global,std::optional<double> forcedWater) {
    if(!weather.cloudsEnabled() || !weather.windEnabled()) {banks_.clear();valid_=false;return;}
    const auto anchor=weather.directionAt(0,0);
    const double radius=world.config().radius;
    if(valid_ && config_==world.config() && global_==global.enabled() && forced_==forcedWater &&
       step_==weather.steps()/15 && length(anchor-weatherAnchor_)<1e-10) return;
    weatherAnchor_=anchor;config_=world.config();step_=weather.steps()/15;forced_=forcedWater;global_=global.enabled();valid_=true;
    banks_.clear();if(forcedWater && *forcedWater<.002) return;
    const auto localEast=east(anchor),localNorth=north(anchor);
    const Noise patches(config_.seed^0xb981b5ULL);
    constexpr std::array<Vec3,6> faces{{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}};
    struct Band {double cell,inner,innerEnd,outer,outerEnd;};
    constexpr std::array<Band,3> bands{{{1800,0,0,17000,24500},{5100,17000,24500,53000,74000},{14500,53000,74000,155000,215000}}};
    for(std::size_t level=0;level<bands.size();++level) {
        const auto band=bands[level];
        for(std::size_t f=0;f<faces.size();++f) {
            const auto face=faces[f];const double facing=dot(face,anchor);
            const double reach=band.outerEnd+band.cell;
            if(facing<1/std::sqrt(3.)-reach/radius) continue;
            const auto right=normalized(cross(std::abs(face.y)<.5 ? Vec3{0,1,0} : Vec3{0,0,1},face)),down=cross(right,face);
            // If the cap crosses the chart horizon, any point on this face can qualify.
            const bool entireFace=facing<=reach/radius;
            const double cx=entireFace ? 0 : dot(anchor,right)*radius/facing;
            const double cy=entireFace ? 0 : dot(anchor,down)*radius/facing;
            const double span=entireFace ? radius : reach/std::pow(facing-reach/radius,2)+band.cell;
            const auto low=[&](double v){return static_cast<int>(std::floor(std::max(-radius,v-span)/band.cell));};
            const auto high=[&](double v){return static_cast<int>(std::floor(std::min(radius,v+span)/band.cell));};
            for(int j=low(cy);j<=high(cy);++j) for(int i=low(cx);i<=high(cx);++i) {
                const auto id=hash64(hash64(config_.seed^hash64(f+6*level+751))^hash64(static_cast<std::uint64_t>(i))^hash64(static_cast<std::uint64_t>(j)+4294967371ULL));
                const double x=(i+.08+.84*randomUnit(id))*band.cell,y=(j+.08+.84*randomUnit(id+1))*band.cell;
                if(std::abs(x)>=radius || std::abs(y)>=radius) continue;
                const auto p=normalized(face*radius+right*x+down*y);
                if(randomUnit(id+2)>std::pow(dot(p,face),3)) continue;
                const double range=length(p-anchor)*radius;
                const double fade=(level ? smoothstep(band.inner,band.innerEnd,range) : 1-localCloudWeight(range))*(1-smoothstep(band.outer,band.outerEnd,range));
                if(fade<=.001) continue;
                const double k=radius/std::max(.05,dot(p,anchor));
                const double lx=dot(p,localEast)*k,lz=dot(p,localNorth)*k;
                const double inset=std::min(1.,9400/std::max(1.,std::hypot(lx,lz)));
                const auto local=weather.sampleLocal(lx*inset,lz*inset);
                const auto synoptic=global.sample(p);
                const double nest=synoptic.available ? smoothstep(9500,45000,range) : 0;
                const double water=forcedWater.value_or(mix(local.cloudWater,synoptic.cloud,nest));
                if(water<.002) continue;
                const double weatherPattern=patches.fbm(p*(radius/19500),3);
                const double density=clamp((1-std::exp(-7*water))*(1+.9*weatherPattern),0.,1.);
                const double alpha=fade*density*(.61+.28*randomUnit(id+3));
                if(alpha<.004) continue;
                const double width=band.cell*(.74+.65*randomUnit(id+4));
                const double height=weather.layerAltitude()+450*weatherPattern+(randomUnit(id+5)-.5)*690;
                const double lifetime=650+700*randomUnit(id+6);
                Vec3 velocity=local.velocity*(1-nest)+synoptic.velocity*nest;
                const double speed=length(velocity);if(speed*lifetime>width*1.2) velocity=velocity*(width*1.2/(speed*lifetime));
                banks_.push_back({p*(radius+height),velocity,p,width,300+260*static_cast<double>(level)+420*randomUnit(id+7),lifetime,randomUnit(id+8),
                                  static_cast<float>(alpha),static_cast<float>(.83+.16*randomUnit(id+9))});
            }
        }
    }
}
}
