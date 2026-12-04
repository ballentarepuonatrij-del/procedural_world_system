#include "planet/model.hpp"
#include <stdexcept>

namespace planet {
namespace {
Color blendColor(Color a,Color b,double t) {
    return {static_cast<float>(mix(a.r,b.r,t)),static_cast<float>(mix(a.g,b.g,t)),static_cast<float>(mix(a.b,b.b,t))};
}
constexpr std::array<Color,8> rockPalette{{
    {.27f,.30f,.32f},{.31f,.35f,.31f},{.66f,.55f,.50f},{.46f,.45f,.49f},
    {.72f,.43f,.26f},{.36f,.40f,.43f},{.74f,.72f,.60f},{.40f,.45f,.31f}
}};
Color rockTint(Rock r,double brightness) {
    const auto c=rockBaseColor(r);
    const auto factor=static_cast<float>(brightness);
    return {c.r*factor,c.g*factor,c.b*factor};
}
}
Color rockBaseColor(Rock r) {return rockPalette.at(static_cast<std::size_t>(r));}
std::uint64_t sedimentSequenceSeed(std::uint64_t worldSeed) {return hash64(worldSeed^0xc875a02ULL);}
SedimentaryBed sedimentaryBed(std::uint64_t sequenceSeed,std::int64_t index) {
    const auto key=hash64(sequenceSeed+static_cast<std::uint64_t>(index));
    return {.62*randomUnit(key),randomUnit(key+1),.89+.21*randomUnit(key+2)};
}
std::string_view rockName(Rock r) {
    constexpr std::array names{"basalt","gabbro","granite","gneiss","sandstone","shale","limestone","peridotite"};
    return names.at(static_cast<std::size_t>(r));
}
std::string_view crustName(CrustKind c) {
    constexpr std::array names{"oceanic","transitional","continental"};
    return names.at(static_cast<std::size_t>(c));
}
std::string_view boundaryName(PlateBoundary k) {
    constexpr std::array names{"interior","convergent","divergent","transform"};
    return names.at(static_cast<std::size_t>(k));
}
Tectonics World::plateMotion(Vec3 up,const PlateBlend& blend,const std::array<double,plateCount>& weights) const {
    const auto owner=static_cast<std::size_t>(std::max_element(weights.begin(),weights.end())-weights.begin());
    const auto& a=plates_[owner];
    std::size_t neighbor=owner;
    double closest=2,strain=0;
    for(std::size_t i=0;i<plateCount;++i) {
        const auto& plate=plates_[i];
        // Negative divergence of the smoothly weighted rigid velocities, up to
        // the common angular scale. A single rotating plate has zero divergence.
        strain+=weights[i]*dot(cross(plate.spin,up),blend.meanCenter-plate.center);
        if(i==owner) continue;
        const double clearance=dot(up,a.center-plate.center)*a.inverseSpan[i];
        if(clearance<closest) {closest=clearance;neighbor=i;}
    }
    const auto& b=plates_[neighbor];
    // The bisector normal points from the neighbour into the owning plate.
    const Vec3 normal=(a.center-b.center)*a.inverseSpan[neighbor];
    const Vec3 onBoundary=normalized(up-normal*closest);
    const Vec3 relative=cross(b.spin-a.spin,onBoundary);
    const double angle=std::asin(clamp(closest,0.,1.));
    Tectonics t;
    t.plate=static_cast<unsigned>(owner+1);
    t.neighbor=static_cast<unsigned>(neighbor+1);
    t.velocity=cross(a.spin,up);
    t.closing=dot(relative,normal);
    t.shear=std::abs(dot(relative,cross(onBoundary,normal)));
    t.boundaryDistance=config_.radius*angle;
    t.belt=1-smoothstep(.006,.045,angle);
    if(t.belt>0) {
        if(std::abs(t.closing)<.65*t.shear) t.boundary=PlateBoundary::Transform;
        else t.boundary=t.closing>=0 ? PlateBoundary::Convergent : PlateBoundary::Divergent;
    }
    t.continentalFraction=blend.land;
    t.crust=CrustKind::Transitional;
    if(blend.land<.3) t.crust=CrustKind::Oceanic;
    else if(blend.land>.7) t.crust=CrustKind::Continental;
    const double compression=strain/blend.weight;
    t.shortening=smoothstep(.035,.9,compression);
    const double province=noise_.value(up*18+Vec3{19,47,13});
    const double oceanic=6600+1100*province;
    const double continental=33500+4200*province+21800*t.shortening-9800*smoothstep(.035,.9,-compression);
    t.thickness=mix(oceanic,continental,blend.land)*std::min(1.,config_.radius/6371000.);
    return t;
}
Tectonics World::tectonics(Vec3 up) const {
    up=normalized(up);
    std::array<double,plateCount> weights;
    const auto blend=plateBlend(up,weights);
    return plateMotion(up,blend,weights);
}
GeologyColumn World::geology(Vec3 up) const {
    return geology(up,elevation(up));
}
GeologyColumn World::geology(Vec3 up,double groundElevation,bool localKarst) const {
    up=normalized(up);
    std::array<double,plateCount> weights;
    const auto blend=plateBlend(up,weights);
    GeologyColumn c;
    c.tectonics=plateMotion(up,blend,weights);
    c.surface=groundElevation;
    const Vec3 m=up*config_.radius;
    const Noise geologyNoise(config_.seed^0x73ba2931ULL);
    const double province=geologyNoise.value(up*28+Vec3{4,19,37});
    const double basin=smoothstep(-.18,.40,landformProvince(m,config_.seed));
    const double regional=mix(-4800.,550.,blend.land)+regionalUplift(up,blend);
    // The basement datum follows regional uplift and folds. A gorge or a cave
    // cuts through these contacts, so bedding continues across opposing walls.
    const double fold=75*geologyNoise.value(m/2300)+14*geologyNoise.value(m/340);
    c.basement=regional+blend.land*(310+640*c.tectonics.shortening)+530*province-1050*basin+fold;
    c.bedSpacing=28+12*geologyNoise.value(up*32+Vec3{2,9,13});
    c.carbonate=.12+.38*smoothstep(-.4,.5,province);
    const auto address=caveAddress(up,config_.radius,config_.seed);
    if(localKarst && address.eligible && length(up-address.anchor)*config_.radius<650) {
        if(const auto cave=caveSite(up,650,false);cave && !cave->coastal) {
            const auto local=cave->local(up);
            const double lens=1-smoothstep(.72,1.22,std::hypot(local.x/230,(local.z-95)/380));
            c.basement=mix(c.basement,std::min(c.basement,cave->base-230+fold*.15),lens);
            c.carbonate=mix(c.carbonate,1.,lens);
        }
    }
    c.basement=std::max(c.basement,c.surface-.4*c.tectonics.thickness);
    c.sequenceSeed=sedimentSequenceSeed(config_.seed);
    return c;
}
RockSample GeologyColumn::rockAt(double elevation) const {
    if(!std::isfinite(elevation)) throw std::invalid_argument("Invalid rock elevation");
    elevation=std::min(elevation,surface);
    if(elevation<=moho()) return {Rock::Peridotite,rockTint(Rock::Peridotite,1)};
    if(elevation<basement) {
        const double depth=std::min(surface,basement)-elevation;
        Rock rock;
        if(tectonics.continentalFraction<.5)
            rock=depth<tectonics.thickness*.27 ? Rock::Basalt : Rock::Gabbro;
        else
            rock=depth>tectonics.thickness*.48 || tectonics.shortening>.55 ? Rock::Gneiss : Rock::Granite;
        const double shade=rock==Rock::Gneiss ? .94+.09*std::sin((elevation-basement)*.55) : 1;
        return {rock,rockTint(rock,shade)};
    }
    // Vary bed thickness without gaps: adjoining beds share each perturbed contact.
    const double position=(elevation-basement)/bedSpacing;
    auto index=static_cast<std::int64_t>(std::floor(position));
    auto layer=sedimentaryBed(sequenceSeed,index);
    if(position<static_cast<double>(index)+layer.offset) {
        --index;
        layer=sedimentaryBed(sequenceSeed,index);
    }
    const auto lithology=[&](double facies) {
        if(facies<carbonate) return Rock::Limestone;
        return facies<carbonate+(1-carbonate)*.58 ? Rock::Sandstone : Rock::Shale;
    };
    const auto rock=lithology(layer.composition);
    const auto color=rockTint(rock,layer.brightness);
    const double fromContact=position-(static_cast<double>(index)+layer.offset);
    if(fromContact>=.12*1.62) return {rock,color};
    const auto next=sedimentaryBed(sequenceSeed,index+1);
    const auto previous=sedimentaryBed(sequenceSeed,index-1);
    const double width=1+next.offset-layer.offset;
    return {rock,blendColor(rockTint(lithology(previous.composition),previous.brightness),color,smoothstep(0,.12*width,fromContact))};
}
Color boundaryColor(PlateBoundary b) {
    if(b==PlateBoundary::Convergent) return {.77f,.15f,.09f};
    if(b==PlateBoundary::Divergent) return {.08f,.85f,.83f};
    return {.57f,.26f,.72f};
}
Color tectonicMapColor(const Tectonics& t) {
    const double km=t.thickness/1000;
    const Color ocean{.13f,.34f,.50f},shelf{.37f,.66f,.64f},continent{.84f,.66f,.39f},root{.95f,.84f,.66f};
    auto color=blendColor(blendColor(ocean,shelf,smoothstep(5,18,km)),
                          blendColor(continent,root,smoothstep(32,55,km)),smoothstep(.24,.76,t.continentalFraction));
    return blendColor(color,boundaryColor(t.boundary),t.belt*t.belt);
}
} // namespace planet
