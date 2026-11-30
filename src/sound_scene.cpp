#include "planet/sound.hpp"
#include "planet/landscape.hpp"
#include "planet/rivers.hpp"

namespace planet {
namespace {
struct ShoreColumn {
    double bed,level;
    bool ocean,river;
    bool wet() const { return level>bed+.0005; }
};

double sourceGain(double distance,double range) {
    return (1-smoothstep(.65*range,range,distance))/(1+3*distance/range);
}
} // namespace

void SoundSceneSampler::survey(const World& world,Vec3 up,const Sample& local) {
    anchor_=up;config_=world.config();shores_={};
    const bool sea=world.modules().enabled(Module::Ocean);
    const bool basins=world.modules().enabled(Module::InlandWaters);
    // A high inland site only needs a survey if a basin could reach it.
    if(!sea || std::abs(local.elevation-config_.seaLevel)>200) {
        const auto patch=basins ? world.landscape()->patch(up) : std::nullopt;
        if(!patch || !inlandLandform(patch->kind) ||
           length(patch->anchor-up)*config_.radius>2*std::max(patch->width,patch->length)+160) return;
    }
    const auto rivers=world.modules().enabled(Module::Rivers) ? world.waterNetwork() : nullptr;
    const auto column=[&](Vec3 p) {
        const auto r=world.relief(p);
        if(r.inland && r.waterLevel>r.elevation+.0005)
            return ShoreColumn{r.elevation,r.waterLevel,false,false};
        if(rivers) {
            const auto river=rivers->sample(p);
            if(river.wet && river.level>config_.seaLevel+.02)
                return ShoreColumn{r.elevation,river.level,false,true};
        }
        return ShoreColumn{r.elevation,sea ? config_.seaLevel : r.elevation,sea,false};
    };
    // Rivers have their own continuous centreline source, including narrow streams
    // that would fall between these rays. Only coastlines and basin edges are surveyed.
    const auto center=column(up);
    const auto right=east(up),forward=north(up);
    for(std::size_t i=0;i<shores_.size();++i) {
        const double angle=tau*static_cast<double>(i)/static_cast<double>(shores_.size());
        const auto along=right*std::cos(angle)+forward*std::sin(angle);
        auto before=center;Vec3 previous=up;
        for(double metres:{10.,35.,80.,160.}) {
            const auto p=normalized(up+along*(metres/config_.radius));
            const auto after=column(p);
            if(before.wet()!=after.wet() && !before.river && !after.river) {
                const auto wet=before.wet() ? before : after;
                const double rise=after.bed-before.bed;
                const double fraction=std::abs(rise)>.0005 ? clamp((wet.level-before.bed)/rise,0.,1.) : .5;
                shores_[i]={normalized(previous+(p-previous)*fraction),before.wet() ? previous : p,
                            wet.level,wet.level-wet.bed,wet.ocean};
                break;
            }
            before=after;previous=p;
        }
    }
}
void SoundSceneSampler::waterSources(SoundScene& s,const World& world,const Simulation& sim,
                                    const Explorer& explorer,const Sample& local) {
    const auto up=explorer.up();const auto& config=world.config();
    const double altitude=explorer.altitude();
    if(altitude-std::max(local.waterLevel,local.elevation)>650) return;
    const double height=sim.motion.significantHeight();
    const double period=sim.motion.meanWavePeriod();
    if(period>0) s.wavePeriod=clamp(period,1.,16.);
    unsigned geometry=0;
    for(auto m:{Module::Ocean,Module::Terrain,Module::Landforms,Module::InlandWaters,Module::Rivers,Module::Caves})
        if(world.modules().enabled(m)) geometry|=1U<<static_cast<unsigned>(m);
    if(config!=config_ || geometry!=geometry_ || length(up-anchor_)*config.radius>=10) {
        geometry_=geometry;
        survey(world,up,local);
    }
    double oceanShore=0,lakeShore=0,panSum=0,weights=0;
    for(const auto& shore:shores_) if(shore.depth>0) {
        const auto offset=(shore.edge-up)*config.radius;
        const double distance=std::hypot(length(offset),altitude-shore.level);
        const double gain=sourceGain(distance,shore.ocean ? 160 : 85)*
            sim.water.iceAt(shore.wetPoint,shore.depth,shore.level,shore.ocean).waveFactor();
        auto& shoreGain=shore.ocean ? oceanShore : lakeShore;
        shoreGain=std::max(shoreGain,gain);
        const double weight=gain*gain;
        panSum+=weight*dot(offset,s.right)/std::max(4.,distance);
        weights+=weight;
    }
    s.waterPan=weights>0 ? clamp(panSum/weights,-1.,1.) : 0;
    double openSea=0;
    if(local.ocean) openSea=sim.water.iceAt(up,local.waterDepth,local.waterLevel,true).waveFactor()*
        sourceGain(std::abs(altitude-local.waterLevel),300);
    s.water=std::max(openSea,.5*oceanShore)*clamp(height/3.,0.,1.);
    s.breakers=oceanShore*smoothstep(.12,1.45,height);
    const double coastalLap=oceanShore*(1-.55*smoothstep(.25,1.2,height));
    s.lapping=std::max(lakeShore,coastalLap)*std::sqrt(clamp(height/.18,0.,1.));
    if(lakeShore>0) s.freshwaterLapShare=lakeShore/(lakeShore+coastalLap);

    if(world.modules().enabled(Module::Rivers)) {
        const auto river=world.waterNetwork()->sample(up);
        if(river.channel && river.speed>0) {
            const double range=clamp(40.+river.width*.8,40.,150.);
            const double bank=std::max(0.,river.distance-.5*river.width);
            const double gain=sourceGain(std::hypot(bank,altitude-river.level),range);
            if(gain>0) {
                const double centerDepth=river.discharge/(.8*river.width*river.speed);
                const double open=sim.water.iceAt(river.center,centerDepth,river.level,false,river.speed).waveFactor();
                s.stream=gain*open*std::sqrt(clamp(river.speed/1.5,0.,1.));
                s.streamSize=smoothstep(2.,65.,river.width);
                s.streamPan=clamp(dot((river.center-up)*config.radius,s.right)/std::max({4.,river.width*.4,river.distance}),-1.,1.);
            }
        }
    }
    if(!local.ocean && !local.freshwater && sim.water.enabled()) {
        const auto ground=sim.water.sample(up);
        if(ground.available && ground.depth>.015) {
            const double runoff=smoothstep(.03,.7,std::hypot(ground.velocity.east,ground.velocity.north))*
                smoothstep(.015,.12,ground.depth)*ground.weight*sourceGain(std::abs(altitude-ground.bed-ground.depth),30)*
                sim.water.iceAt(up,ground.depth+ground.frozenDepth,ground.bed+ground.depth+ground.frozenDepth,false).waveFactor();
            if(runoff>s.stream) {s.stream=runoff;s.streamSize=0;s.streamPan=0;}
        }
    }
}
SoundScene soundScene(const World& world,const Simulation& simulation,const Explorer& explorer,double volume,bool paused,bool globe) {
    return SoundSceneSampler{}.sample(world,simulation,explorer,volume,paused,globe);
}
SoundScene SoundSceneSampler::sample(const World& world,const Simulation& simulation,const Explorer& explorer,double volume,bool paused,bool globe) {
    SoundScene s;s.seed=world.config().seed;s.listener=explorer.up()*(world.config().radius+explorer.altitude());s.right=explorer.right();
    s.volume=volume;s.underwater=explorer.underwater();s.sheltered=explorer.underground();
    s.audible=world.modules().enabled(Module::Sound) && !paused && !globe &&
        (world.modules().enabled(Module::Atmosphere) || s.underwater);
    if(!s.audible) return s;
    s.thunderEnabled=simulation.global.enabled() && simulation.global.cloudsEnabled();
    const auto air=simulation.weather.sample(explorer.up());const auto climate=world.sample(explorer.up(),simulation.weather.seconds());
    s.temperature=std::isfinite(climate.temperature) ? clamp(climate.temperature,180.0,340.0) : 288.15;
    const auto snow=simulation.water.snow.atmosphere(world,simulation.weather,explorer.up(),std::max(climate.elevation,climate.waterLevel));
    const auto wind=simulation.water.snow.enabled() && simulation.water.snow.experiment()!=SnowExperiment::Natural ?
        east(explorer.up())*snow.forcing.wind.east+north(explorer.up())*snow.forcing.wind.north : air.velocity*.7;
    const double speed=world.modules().enabled(Module::Wind) ? length(wind) : 0;
    s.wind=clamp(speed/45,0.0,1.0);s.windPan=speed>0 ? clamp(-dot(wind,explorer.right())/speed,-1.0,1.0) : 0;
    s.rain=clamp(std::sqrt((air.rainRate*3600*(1-snow.fraction)+simulation.rainExperiment())/80),0.0,1.0);
    if(world.modules().enabled(Module::SurfaceDetail) && world.modules().enabled(Module::Biomes) && !climate.ocean) {
        const double vegetation=forestBiome(climate.biome) ? 1 :
            (climate.biome==Biome::Grassland ? .3 : (climate.biome==Biome::Tundra ? .05 : 0));
        s.rustle=vegetation*clamp(speed/14,0.0,1.0);
    }
    if(world.modules().enabled(Module::WaterMotion)) waterSources(s,world,simulation,explorer,climate);
    if(s.sheltered) {s.rain=0;s.rustle=0;}
    if(!s.underwater && world.modules().enabled(Module::Atmosphere)) {
        for(const auto& strike:simulation.global.lightning()) {
            if(length(strike.direction-explorer.up())*world.config().radius>21000) continue;
            const auto source=strike.direction*(world.config().radius+world.surface(strike.direction));
            const double distance=length(source-s.listener);
            if(distance>20000) continue;
            const auto toward=normalized(source-s.listener);
            s.strikes.push_back({hash64(strike.id^hash64(strike.cycle)^hash64(strike.generation+51)),distance,
                clamp(dot(toward,explorer.right()),-1.0,1.0),strike.strength,simulation.global.effectsTime()-strike.time,source});
        }
    }
    return s;
}
} // namespace planet
