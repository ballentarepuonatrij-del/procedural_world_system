#include "forest_stand.hpp"
#include "planet/rivers.hpp"

namespace planet {
double forestClosure(const Noise& patches,Vec3 up,double radius) {
    const auto p=up*radius;
    return smoothstep(-.40,.38,.72*patches.value(p/57.)+.28*patches.value(p/155.+Vec3{11,5,7}));
}

void addForestCohort(const World& world,const SurfaceObject& parent,double closure,bool flowering,
                     std::vector<ForestCandidate>& sites) {
    const double radius=world.config().radius;
    const auto across=east(parent.up),along=north(parent.up);
    const double turn=tau*randomUnit(parent.id+1421);
    // Two canopy positions and two younger positions. Gaps admit more recruits.
    const std::array chances{.45+.53*closure,.18+.78*closure,.97-.35*closure,.62-.43*closure};
    for(unsigned i=0;i<chances.size();++i) {
        const auto id=hash64(parent.id^hash64(0xf03e5700ULL+i));
        if(randomUnit(id)>chances[i]) continue;
        const double angle=turn+2.39996323*i+.64*(randomUnit(id+1)-.5);
        const double range=mix(3.6,seedReach,randomUnit(id+2));
        const auto up=normalized(parent.up+(across*std::cos(angle)+along*std::sin(angle))*(range/radius));
        const auto ground=world.climatology(up);
        if(!forestBiome(ground.biome) || ground.ocean || ground.freshwater || ground.elevation<=world.config().seaLevel+2 ||
           ground.temperature<=267 || ground.temperature>=315 || ground.precipitation<=180) continue;
        if(world.modules().enabled(Module::Rivers) && world.waterNetwork()->sample(up).wet) continue;
        if(const auto cave=world.caveSite(up);cave && cave->exposedRock(up)>.35) continue;
        const double dx=(world.elevation(normalized(up+east(up)*(2/radius)))-ground.elevation)/2;
        const double dy=(world.elevation(normalized(up+north(up)*(2/radius)))-ground.elevation)/2;
        const double slope=std::hypot(dx,dy);
        if(slope>=.65) continue;
        SurfaceObject tree{};
        tree.kind=DetailKind::Tree;tree.id=id;tree.up=up;tree.elevation=ground.elevation;
        tree.angle=tau*randomUnit(id+4);tree.species=parent.species;tree.evergreen=parent.evergreen;
        tree.suitability=plantSuitability(tree.species,ground,slope,0,world.config().seaLevel);
        if(tree.suitability<=0) continue;
        const auto& traits=plantTraits(tree.species);
        tree.height=traits.height*(.72+.40*randomUnit(id+5));tree.radius=tree.height*traits.widthRatio;
        tree.recruit=i>=2;
        if(flowering) tree.flowerCycle=flowerCycle(tree.species,id,world.config(),up,ground);
        sites.push_back({tree,true,true});
    }
}

void resolveForestCrowns(std::vector<ForestCandidate>& sites,Vec3 center,double extent,double radius) {
    if(std::none_of(sites.begin(),sites.end(),[](const auto& c){return c.woodland && c.site.kind==DetailKind::Tree;})) return;
    const auto eastAxis=east(center),northAxis=north(center);
    const int half=static_cast<int>(std::ceil(extent/crownReach))+2,side=2*half+1;
    struct Neighbours {int x{},z{},next=-1;double canopy{};};
    std::vector<int> first(static_cast<std::size_t>(side*side),-1);
    std::vector<Neighbours> grid(sites.size());
    for(std::size_t i=0;i<sites.size();++i) {
        const auto& tree=sites[i].site;
        if(tree.kind!=DetailKind::Tree) continue;
        auto& cell=grid[i];
        cell.x=half+static_cast<int>(std::floor(dot(tree.up,eastAxis)*radius/crownReach));
        cell.z=half+static_cast<int>(std::floor(dot(tree.up,northAxis)*radius/crownReach));
        auto& head=first[static_cast<std::size_t>(cell.z*side+cell.x)];
        cell.next=head;head=static_cast<int>(i);
        const auto state=plantState(tree.species,tree.id,0,tree.suitability,false,tree.recruit);
        cell.canopy=smoothstep(.7,15.,tree.height*state.size);
    }
    const auto visit=[&](std::size_t i,const auto& fn) {
        const auto& cell=grid[i];
        for(int z=cell.z-1;z<=cell.z+1;++z) for(int x=cell.x-1;x<=cell.x+1;++x)
            for(int j=first[static_cast<std::size_t>(z*side+x)];j>=0;j=grid[static_cast<std::size_t>(j)].next) {
                const auto k=static_cast<std::size_t>(j);
                if(k!=i) fn(k,length(sites[i].site.up-sites[k].site.up)*radius);
            }
    };
    // Competing additions have a fixed priority even across query and cube-face edges.
    for(std::size_t i=0;i<sites.size();++i) if(sites[i].companion) {
        visit(i,[&](std::size_t k,double d) {
            if(d<rootSpacing && (!sites[k].companion || sites[k].site.id<sites[i].site.id)) sites[i].retained=false;
        });
    }
    for(std::size_t i=0;i<sites.size();++i) {
        auto& c=sites[i];
        if(!c.woodland || !c.retained || c.site.kind!=DetailKind::Tree) continue;
        unsigned lightLoss=0;
        visit(i,[&](std::size_t k,double d) {
            if(d<crownReach && sites[k].retained)
                lightLoss+=static_cast<unsigned>(std::lround(1024*grid[k].canopy*(1-smoothstep(2.,crownReach,d))));
        });
        c.site.competition=static_cast<float>(-std::expm1(-.68*lightLoss/1024.));
    }
}
}
