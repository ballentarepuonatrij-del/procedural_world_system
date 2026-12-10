#include "planet/stones.hpp"
#include "planet/rivers.hpp"
#include "planet/hydrology.hpp"
#include <stdexcept>

namespace planet {
StoneFoundation stoneFoundation(const World& world,const Hydrology* water,const SurfaceObject& stone) {
    const auto up=stone.up,across=east(up),along=north(up);
    const auto ground=[&](Vec3 p) {return water ? water->ground(world,p) : world.elevation(p);};
    const double height=water ? water->ground(world,up,stone.elevation) : stone.elevation;
    const double span=std::max(.65,stone.radius*.60),offset=span/world.config().radius;
    const auto grade=[&](Vec3 axis) {
        return (ground(normalized(up+axis*offset))-ground(normalized(up-axis*offset)))/(2*span);
    };
    return {height,normalized(up-across*grade(across)-along*grade(along))};
}
double mossSuitability(const Sample& h) {
    if(!std::isfinite(h.temperature) || h.ocean || h.freshwater || h.biome==Biome::Ice ||
       h.biome==Biome::Desert || h.biome==Biome::Beach) return 0;
    const double warmth=smoothstep(263.,277.,h.temperature)*(1-smoothstep(301.,312.,h.temperature));
    const double moisture=clamp(smoothstep(340.,1100.,h.precipitation)+.42*h.wetness,0.,1.);
    return warmth*moisture*(forestBiome(h.biome) ? 1. : h.biome==Biome::Wetland ? .94 : .68);
}
namespace {
void finishStone(const World& world,SurfaceObject& stone,const Sample& h) {
    const auto column=world.geology(stone.up,h.elevation);
    stone.lithology=column.rockAt(h.elevation).rock;
    // Bedding promotes thin slabs. Individual joint spacings give neighbouring
    // stones different heights even when they came from the same outcrop.
    constexpr std::array aspect{1.05,1.12,1.18,.88,.79,.55,.95,1.08};
    stone.height=stone.radius*aspect[static_cast<std::size_t>(stone.lithology)]*(.64+.65*randomUnit(stone.id+319));
    const double habitat=world.modules().enabled(Module::Biomes) ? mossSuitability(h) : 0.;
    const double colony=.71*randomUnit(stone.id+320)+.29*randomUnit((stone.stoneGroup ? stone.stoneGroup : stone.id)+321);
    if(colony<.82*habitat) stone.moss=static_cast<float>(clamp(.24+.62*habitat+.25*(.5-colony),0.,1.));
}
}
void placeFieldstones(const World& world,SurfaceObject anchor,const Sample& habitat,double dx,double dy,
                      Vec3 query,double range,std::vector<SurfaceObject>& result) {
    const double radius=world.config().radius;
    const auto id=anchor.id;
    const double slope=std::hypot(dx,dy);
    const bool broken=habitat.landform==Landform::Cliff || habitat.landform==Landform::Gorge || habitat.landform==Landform::Mountains;
    const bool pile=id!=0 && randomUnit(id+311)<.15+.18*smoothstep(.05,.70,slope)+(broken ? .13 : 0.);
    anchor.radius=.38+2.05*std::pow(randomUnit(id+5),2);
    if(pile) {
        anchor.stoneGroup=id;
        anchor.radius+=.7+.3*randomUnit(id+316);
    }
    const auto inside=[&](Vec3 up){return length(up-query)*radius<=range;};
    if(inside(anchor.up)) {
        finishStone(world,anchor,habitat);
        result.push_back(anchor);
    }
    if(!pile) return;
    const auto across=east(anchor.up),along=north(anchor.up);
    const double bearing=(slope>.12 ? std::atan2(-dy,-dx) : tau*randomUnit(id+312))+.75*(randomUnit(id+313)-.5);
    const unsigned large=2+static_cast<unsigned>(randomUnit(id+314)*3);
    const unsigned count=large+2+static_cast<unsigned>(randomUnit(id+315)*4);
    for(unsigned i=0;i<count;++i) {
        SurfaceObject child{};
        child.id=hash64(id^hash64(0x937be400ULL+i));child.kind=DetailKind::Rock;child.stoneGroup=id;
        const double ratio=i<large ? .51+.47*randomUnit(child.id+1) : .15+.29*randomUnit(child.id+1);
        child.radius=anchor.radius*ratio;
        const double angle=bearing+i*2.39996323+.48*(randomUnit(child.id+2)-.5);
        // Overlapping shoulders of the larger blocks form a heap. Smaller
        // fragments make an uneven apron, biased downslope on inclined ground.
        const double reach=(anchor.radius+child.radius)*(i<large ? .59+.18*randomUnit(child.id+3) : .75+.45*randomUnit(child.id+3));
        const auto offset=(across*std::cos(angle)+along*std::sin(angle))*reach+
                          (across*std::cos(bearing)+along*std::sin(bearing))*(i<large ? 0. : .45*anchor.radius);
        child.up=normalized(anchor.up+offset/radius);
        if(!inside(child.up)) continue;
        const auto ground=world.climatology(child.up);
        if(ground.ocean || ground.freshwater || ground.biome==Biome::Ice ||
           std::abs(ground.elevation-habitat.elevation)>1.2*length(offset)+.12) continue;
        const double gx=(world.elevation(normalized(child.up+across*(2/radius)))-ground.elevation)/2;
        const double gy=(world.elevation(normalized(child.up+along*(2/radius)))-ground.elevation)/2;
        if(std::hypot(gx,gy)>=1.2) continue;
        if(world.modules().enabled(Module::Rivers) && world.waterNetwork()->sample(child.up).wet) continue;
        if(const auto cave=world.caveSite(child.up);cave && cave->exposedRock(child.up)>.35) continue;
        child.elevation=ground.elevation;child.angle=tau*randomUnit(child.id+4);
        finishStone(world,child,ground);
        result.push_back(child);
    }
}
std::optional<StoneVisit> stoneVisit(std::string_view name) {
    if(name=="pile") return StoneVisit::Pile;
    if(name=="moss") return StoneVisit::Moss;
    if(name=="dry") return StoneVisit::Dry;
    return {};
}
StoneObservation findFieldstone(const World& world,StoneVisit visit) {
    if(!world.modules().enabled(Module::SurfaceDetail)) throw std::runtime_error("Enable Surface detail to visit fieldstones");
    if(visit==StoneVisit::Moss && !world.modules().enabled(Module::Biomes)) throw std::runtime_error("Enable Biomes to visit a mossy boulder");
    const auto home=world.findLand();const double radius=world.config().radius;
    std::vector<std::pair<double,Vec3>> patches;
    for(int i=0;i<896;++i) {
        const auto p=direction(std::asin(1-2*(i+.5)/896),i*pi*(3-std::sqrt(5.))+randomUnit(world.config().seed)*tau);
        const auto h=world.climatology(p);
        if(h.ocean || h.freshwater || h.biome==Biome::Ice || h.elevation<world.config().seaLevel+4) continue;
        const double moisture=mossSuitability(h);
        if((visit==StoneVisit::Moss && moisture<.40) || (visit==StoneVisit::Dry && (h.precipitation>630 || moisture>.22))) continue;
        const double habitat=visit==StoneVisit::Moss ? 2*(1-moisture) : visit==StoneVisit::Dry ? moisture : forestBiome(h.biome) ? .45 : 0.;
        patches.emplace_back(length(p-home)+habitat,p);
    }
    std::sort(patches.begin(),patches.end(),[](const auto& a,const auto& b){return a.first<b.first;});
    for(const auto& [rank,p]:patches) {
        (void)rank;
        const auto sites=surfaceObjects(world,p,90,false);
        std::vector<const SurfaceObject*> targets;
        for(const auto& stone:sites) {
            if(stone.kind!=DetailKind::Rock || stone.radius<1.0) continue;
            if(visit==StoneVisit::Pile ? stone.stoneGroup!=stone.id :
               stone.stoneGroup!=0 || (visit==StoneVisit::Moss ? stone.moss<.60f : stone.moss>0)) continue;
            targets.push_back(&stone);
        }
        std::sort(targets.begin(),targets.end(),[](const auto* a,const auto* b){return a->radius>b->radius;});
        for(const auto* stone:targets) {
            const double distance=(visit==StoneVisit::Pile ? 3.65 : 2.45)*stone->radius+1.;
            const auto nearby=surfaceObjects(world,stone->up,stonePileReach+distance,false);
            const unsigned members=stone->stoneGroup ? static_cast<unsigned>(std::count_if(nearby.begin(),nearby.end(),[&](const auto& s){return s.stoneGroup==stone->id;})) : 1;
            if(visit==StoneVisit::Pile && members<4) continue;
            for(unsigned ray=0;ray<12;++ray) {
                const double angle=ray*2.39996323;
                const auto axis=east(stone->up)*std::sin(angle)+north(stone->up)*(stone->up.y>=0 ? -1. : 1.)*std::cos(angle);
                const auto start=normalized(stone->up+axis*(distance/radius));const auto h=world.climatology(start);
                if(h.ocean || h.freshwater || std::abs(h.elevation-stone->elevation)>.27*distance ||
                   world.surface(start)>h.elevation+.12 || world.caveSite(start)) continue;
                bool clear=true;
                for(const auto& o:nearby) {
                    if(o.id==stone->id || o.collisionRadius()<=0) continue;
                    const auto delta=(o.up-start)*radius;
                    const auto t=clamp(-dot(delta,axis)/distance,0.,1.);
                    const double clearance=o.stoneGroup && o.stoneGroup==stone->stoneGroup ? 0. : o.collisionRadius()+.25;
                    if(length(delta)<o.collisionRadius()+.65 || length(delta+axis*(distance*t))<clearance) {clear=false;break;}
                }
                if(clear) return {start,*stone,members};
            }
        }
    }
    throw std::runtime_error("No accessible fieldstone of this type was found on this planet");
}
} // namespace planet
