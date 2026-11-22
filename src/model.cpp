#include "planet/model.hpp"
#include <mutex>
#include "planet/rivers.hpp"
#include "planet/landscape.hpp"
#include <limits>
#include <stdexcept>

namespace planet {
double Noise::value(Vec3 p) const {
    const auto ix = static_cast<std::int64_t>(std::floor(p.x));
    const auto iy = static_cast<std::int64_t>(std::floor(p.y));
    const auto iz = static_cast<std::int64_t>(std::floor(p.z));
    const auto fade = [](double t) { return t*t*t*(t*(t*6-15)+10); };
    const double u = fade(p.x-static_cast<double>(ix));
    const double v = fade(p.y-static_cast<double>(iy));
    const double w = fade(p.z-static_cast<double>(iz));
    const auto at = [&](int x, int y, int z) {
        auto h = hash64(static_cast<std::uint64_t>(ix+x) ^ seed_);
        h = hash64(h ^ static_cast<std::uint64_t>(iy+y));
        h = hash64(h ^ static_cast<std::uint64_t>(iz+z));
        return 2.0 * static_cast<double>(h >> 11U) * 0x1.0p-53 - 1.0;
    };
    return mix(mix(mix(at(0,0,0), at(1,0,0), u), mix(at(0,1,0), at(1,1,0), u), v),
               mix(mix(at(0,0,1), at(1,0,1), u), mix(at(0,1,1), at(1,1,1), u), v), w);
}
double Noise::fbm(Vec3 p, int octaves) const {
    double result = 0, amplitude = 1, total = 0;
    for (int i = 0; i < octaves; ++i) {
        result += amplitude * value(p);
        total += amplitude;
        p = p*2.03 + Vec3{17.1, 9.2, 13.7};
        amplitude *= 0.5;
    }
    return total > 0 ? result / total : 0;
}
bool Modules::requested(Module m) const {
    const auto index = static_cast<unsigned>(m);
    return index < active_.size() && active_[index];
}
bool Modules::enabled(Module m) const {
    if (!requested(m)) return false;
    if (m == Module::Climate) return requested(Module::Atmosphere);
    if (m == Module::Biomes) return enabled(Module::Climate);
    if (m == Module::SurfaceDetail) return enabled(Module::Terrain);
    if (m == Module::Wind) return enabled(Module::Atmosphere);
    if (m == Module::Clouds) return enabled(Module::Climate) && enabled(Module::Wind);
    if (m == Module::Hydrology) return enabled(Module::Terrain);
    if (m == Module::Erosion) return enabled(Module::Hydrology);
    if (m == Module::Landforms) return enabled(Module::Terrain);
    if (m == Module::Caves) return enabled(Module::Landforms);
    if (m == Module::Rivers) return enabled(Module::Terrain);
    if (m == Module::Snow) return enabled(Module::Terrain) && enabled(Module::Climate);
    if (m == Module::Ice) return enabled(Module::Climate) && (enabled(Module::Ocean) || enabled(Module::Hydrology) || enabled(Module::Rivers) || enabled(Module::InlandWaters));
    if (m == Module::Phenomena) return enabled(Module::Atmosphere);
    if (m == Module::Fauna) return enabled(Module::Terrain) && enabled(Module::Biomes);
    if (m == Module::InlandWaters) return enabled(Module::Terrain);
    if (m == Module::WaterMotion) return enabled(Module::Ocean) || enabled(Module::Hydrology) || enabled(Module::Rivers) || enabled(Module::InlandWaters);
    if (m == Module::PlantGrowth) return enabled(Module::SurfaceDetail) && enabled(Module::Biomes);
    if (m == Module::GlobalWeather) return enabled(Module::Wind) && enabled(Module::Climate);
    return true;
}
void Modules::set(Module m, bool enabled) {
    const auto index = static_cast<unsigned>(m);
    if (index < active_.size()) active_[index] = enabled;
}

Orbit orbit(const Config& c, double seconds) {
    const double meanAnomaly = tau * std::remainder(seconds, c.year) / c.year;
    double eccentricAnomaly = meanAnomaly;
    for (int i = 0; i < 8; ++i)
        eccentricAnomaly -= (eccentricAnomaly-c.eccentricity*std::sin(eccentricAnomaly)-meanAnomaly)
                          / (1-c.eccentricity*std::cos(eccentricAnomaly));
    const double trueAnomaly = std::atan2(std::sqrt(1-c.eccentricity*c.eccentricity)*std::sin(eccentricAnomaly),
                                         std::cos(eccentricAnomaly)-c.eccentricity);
    const double solarLongitude = trueAnomaly + radians(-77.1);
    const double declination = std::asin(std::sin(c.obliquity)*std::sin(solarLongitude));
    const double ascension = std::atan2(std::cos(c.obliquity)*std::sin(solarLongitude), std::cos(solarLongitude));
    // Sidereal rotation = solar rotation + orbital mean rotation.
    const double spin = tau * (std::remainder(seconds, c.day)/c.day + std::remainder(seconds, c.year)/c.year);
    const double distanceAU = 1-c.eccentricity*std::cos(eccentricAnomaly);
    return {direction(declination, ascension-spin), distanceAU, c.solarConstant/(distanceAU*distanceAU), declination};
}
double dailyInsolation(const Config& c, double lat, double seconds) {
    const auto sun = orbit(c, seconds);
    const double a = std::sin(lat)*std::sin(sun.declination);
    const double b = std::cos(lat)*std::cos(sun.declination);
    double hourAngle;
    if (b < 1e-14) hourAngle = a > 0 ? pi : 0;
    else hourAngle = std::acos(clamp(-a/b, -1.0, 1.0));
    return std::max(0.0, sun.irradiance/pi*(hourAngle*a + b*std::sin(hourAngle)));
}
Atmosphere standardAtmosphere(double altitude, double seaTemperature, double surfacePressure, double radius, double gravity) {
    if (!std::isfinite(altitude) || altitude < -10000 || altitude > 1e7 ||
        !std::isfinite(seaTemperature) || seaTemperature < 150 || seaTemperature > 400 ||
        !std::isfinite(surfacePressure) || surfacePressure <= 0 ||
        !std::isfinite(radius) || radius < 100000 || !std::isfinite(gravity) || gravity <= 0)
        throw std::invalid_argument("Atmosphere parameters are outside the supported range");
    const double h = radius*altitude/(radius+altitude);
    constexpr std::array<double, 8> boundaries{0,11000,20000,32000,47000,51000,71000,84852};
    constexpr std::array<double, 7> lapse{-0.0065,0,0.001,0.0028,0,-0.0028,-0.002};
    double temperature = seaTemperature, pressure = surfacePressure;
    const auto integrate = [&](double dh, double rate) {
        const double next = temperature + rate*dh;
        if (rate == 0) pressure *= std::exp(-gravity*dh/(gasConstantAir*temperature));
        else pressure *= std::pow(next/temperature, -gravity/(gasConstantAir*rate));
        temperature = next;
    };
    if (h < 0) integrate(h, lapse[0]);
    else {
        for (std::size_t i=0; i<lapse.size(); ++i) {
            if (h <= boundaries[i]) break;
            integrate(std::min(h, boundaries[i+1])-boundaries[i], lapse[i]);
        }
        // Above the standard-atmosphere table: only a display extrapolation.
        if (h > boundaries.back()) integrate(h-boundaries.back(), 0);
    }
    return {temperature, pressure, pressure/(gasConstantAir*temperature)};
}

std::string_view biomeName(Biome b) {
    constexpr std::array<std::string_view, 14> names{"Ocean", "Ice", "Tundra", "Desert", "Grassland", "Forest", "Rainforest", "Rock", "Wetland", "Freshwater", "Beach", "Boreal forest", "Temperate rainforest", "Alpine meadow"};
    return names.at(static_cast<std::size_t>(b));
}
bool forestBiome(Biome b) {return b==Biome::Forest || b==Biome::Rainforest || b==Biome::BorealForest || b==Biome::TemperateRainforest;}
std::optional<Biome> forestType(std::string_view name) {
    if(name=="jungle") return Biome::Rainforest;
    if(name=="temperate") return Biome::TemperateRainforest;
    if(name=="taiga") return Biome::BorealForest;
    if(name=="mixed") return Biome::Forest;
    return {};
}
World::World(Config config) : config_(config), noise_(config.seed) {
    if (!std::isfinite(config.radius) || config.radius < 100000 || config.radius > 1e8 ||
        !std::isfinite(config.gravity) || config.gravity <= 0 || config.gravity > 100 ||
        !std::isfinite(config.solarConstant) || config.solarConstant <= 0 || config.solarConstant > 3000 ||
        !std::isfinite(config.obliquity) || config.obliquity < 0 || config.obliquity > pi/2 ||
        !std::isfinite(config.eccentricity) || config.eccentricity < 0 || config.eccentricity > 0.2 ||
        !std::isfinite(config.day) || config.day < 60 || !std::isfinite(config.year) || config.year < config.day ||
        !std::isfinite(config.seaLevel) || std::abs(config.seaLevel)>5000 ||
        !std::isfinite(config.emissivity) || config.emissivity < 0.3 || config.emissivity > 1 ||
        !std::isfinite(config.albedo) || config.albedo < 0 || config.albedo > 0.8)
        throw std::invalid_argument("Planet configuration is outside the supported terrestrial range");
    for (std::size_t i=0; i<plates_.size(); ++i) {
        const auto s = config.seed + static_cast<std::uint64_t>(i)*7;
        const double y = 2*randomUnit(s)-1;
        const double azimuth = tau*randomUnit(s+1);
        const Vec3 center{std::sqrt(1-y*y)*std::cos(azimuth), y, std::sqrt(1-y*y)*std::sin(azimuth)};
        const double angle = tau*randomUnit(s+2);
        const Vec3 velocity=east(center)*std::cos(angle)+north(center)*std::sin(angle);
        plates_[i]={center,velocity,randomUnit(s+3),cross(center,velocity)*(2+6*randomUnit(s+4)),{}};
    }
    for(std::size_t i=0;i<plateCount;++i) for(std::size_t j=0;j<i;++j)
        plates_[i].inverseSpan[j]=plates_[j].inverseSpan[i]=1/std::max(1e-15,length(plates_[i].center-plates_[j].center));
    for (std::size_t i=0; i<annualSolar_.size(); ++i) {
        double sum = 0;
        for (int day=0; day<96; ++day)
            sum += dailyInsolation(config_, radians(static_cast<double>(i)-90), (day+0.5)*config_.year/96);
        annualSolar_[i] = sum/96;
    }
}
double World::elevation(Vec3 p) const { return relief(p).elevation; }
std::shared_ptr<const RiverNetwork> World::waterNetwork() const {
    const bool landforms=modules_.enabled(Module::Landforms),terrain=modules_.enabled(Module::Terrain);
    if(waterNetwork_ && waterLandforms_==landforms && waterTerrain_==terrain) return waterNetwork_;
    static std::mutex atlasMutex;const std::lock_guard lock(atlasMutex);
    struct Cached {Config config;bool landforms,terrain;std::shared_ptr<const RiverNetwork> network;};
    // Each thread owns its World snapshot; the shared immutable atlas pool
    // is protected during lookup/creation and retains three recent worlds.
    static std::vector<Cached> cache;
    for(const auto& entry:cache) if(entry.config==config_ && entry.landforms==landforms && entry.terrain==terrain) {
        waterNetwork_=entry.network;waterLandforms_=landforms;waterTerrain_=terrain;return waterNetwork_;
    }
    waterNetwork_=std::make_shared<RiverNetwork>(*this);waterLandforms_=landforms;waterTerrain_=terrain;
    if(cache.size()>=3) cache.erase(cache.begin());
    cache.push_back({config_,landforms,terrain,waterNetwork_});return waterNetwork_;
}
World::PlateBlend World::plateBlend(Vec3 p,std::array<double,plateCount>& weights) const {
    double best = -2;
    for (std::size_t i=0; i<plates_.size(); ++i) {
        weights[i] = dot(p, plates_[i].center);
        best = std::max(best,weights[i]);
    }
    double weight=0, squaredWeight=0, continental=0;
    Vec3 meanCenter{},meanVelocity{};
    for (std::size_t i=0; i<plates_.size(); ++i) {
        const double w = std::exp(48*(weights[i]-best));
        weights[i]=w;
        weight+=w; squaredWeight+=w*w; continental+=w*plates_[i].continental;
        meanCenter+=plates_[i].center*w; meanVelocity+=plates_[i].velocity*w;
    }
    const double blendedPlate = continental/weight;
    const double continent = noise_.fbm(p*2.7,5) + (blendedPlate-0.52)*0.55;
    const double land = smoothstep(-0.12,0.19,continent);
    // Smooth plate mixtures avoid cracks at Voronoi triple junctions.
    const double convergence = clamp(0.45+10*dot(meanVelocity/weight,meanCenter/weight),0.0,1.0);
    const double boundary = clamp(2*(1-squaredWeight/(weight*weight)),0.0,1.0);
    return {land,convergence,boundary,weight,meanCenter/weight};
}
double World::regionalUplift(Vec3 p,const PlateBlend& blend) const {
    const double ridge = 1-std::abs(noise_.fbm(p*110,4));
    return blend.boundary*blend.convergence*6400*ridge*ridge*blend.land;
}
Relief World::rawRelief(Vec3 p) const {
    if (!modules_.enabled(Module::Terrain)) return {};
    p=normalized(p);std::array<double,plateCount> weights;
    const auto blend=plateBlend(p,weights);const double land=blend.land;
    const double mountains=regionalUplift(p,blend);
    const double rolling = noise_.fbm(p*900,5) * (30 + 140*land);
    // Metric wavelengths fill the gap between continental terrain and walking scale.
    // These are continuous geometric approximations, not an erosion simulation.
    const Vec3 metres = p*config_.radius;
    const double hills = noise_.fbm(metres/620.0,3)*(12+24*land);
    const double detail = noise_.fbm(metres/150.0,3)*7.0
                        + noise_.value(metres/32.0)*1.1
                        + noise_.value(metres/9.0)*0.22;
    const double height=mix(-4800.0,550.0,land)+mountains+rolling+hills+detail;
    return modules_.enabled(Module::Landforms) ? shapeLandforms(p,config_.radius,config_.seaLevel,config_.seed,height,mountains/4000) : Relief{height};
}
double World::surface(Vec3 p) const {
    const auto terrain=relief(p);double h=terrain.elevation;
    if(terrain.inland) h=std::max(h,terrain.waterLevel);
    if(modules_.enabled(Module::Rivers)) {const auto river=waterNetwork()->sample(p);if(river.wet) h=std::max(h,river.level);}
    return modules_.enabled(Module::Ocean) ? std::max(h, config_.seaLevel) : h;
}
double World::annualInsolation(double lat) const {
    const double index = clamp(degrees(lat)+90.0,0.0,180.0);
    const auto lower = static_cast<std::size_t>(std::floor(index));
    return mix(annualSolar_[lower], annualSolar_[std::min(lower+1,annualSolar_.size()-1)], index-static_cast<double>(lower));
}
double World::equilibriumTemperature(double annualSun) const {
    const double transported=.65*annualSun+.35*config_.solarConstant/4;
    return std::pow(transported*(1-config_.albedo)/(stefanBoltzmann*config_.emissivity),.25);
}
double World::referenceTemperature(Vec3 p,double elevation) const {
    const double sea=clamp(equilibriumTemperature(annualInsolation(latitude(p))),180.,340.);
    return standardAtmosphere(elevation,sea,101325,config_.radius,config_.gravity).temperature;
}
double World::annualRainfall(Vec3 p) const {
    const double lat=std::abs(degrees(latitude(p)));
    return (120+2100*std::exp(-std::pow(lat/16,2))+1000*std::exp(-std::pow((lat-52)/17,2)))*
        (.75+.5*noise_.value(p*18));
}
Sample World::sample(Vec3 p, double seconds) const {
    return evaluate(p,seconds,false);
}
Sample World::climatology(Vec3 p) const {
    return evaluate(p,0,true);
}
Sample World::evaluate(Vec3 p, double seconds, bool annualMean) const {
    p = normalized(p);
    Sample s;
    const auto terrain=relief(p); s.elevation=terrain.elevation; s.landform=terrain.type;
    s.ocean = modules_.enabled(Module::Ocean) && s.elevation < config_.seaLevel;
    const auto river=modules_.enabled(Module::Rivers) ? waterNetwork()->sample(p) : RiverSample{};
    s.inland=terrain.inland;s.wetness=terrain.wetness;s.sand=terrain.sand;s.waterLevel=terrain.inland ? terrain.waterLevel : s.elevation;
    if(river.wet && river.level>config_.seaLevel+.02) s.waterLevel=std::max(s.waterLevel,river.level);
    s.freshwater=s.waterLevel>s.elevation+.0005;
    if(s.freshwater) s.ocean=false;
    if(s.ocean) s.waterLevel=config_.seaLevel;
    s.waterDepth=std::max(0.,s.waterLevel-s.elevation);
    const double height = s.ocean || s.freshwater ? s.waterLevel : s.elevation;
    const double lat = latitude(p);
    const double annual = annualInsolation(lat);
    const auto sun = orbit(config_,seconds);
    s.insolation = annualMean ? annual : sun.irradiance * std::max(0.0,dot(p,sun.sunDirection));
    double seaTemperature = 288.15, meanSeaTemperature=288.15;
    if (modules_.enabled(Module::Climate)) {
        const double equilibrium = equilibriumTemperature(annual);
        const double feedback = 4*stefanBoltzmann*config_.emissivity*std::pow(equilibrium,3);
        const double heatCapacity = s.ocean ? 4.18e6*30 : 2e6*2+4.18e6*std::min(20.,s.waterDepth);
        const double omega = tau/config_.year;
        const double lag = std::atan(omega*heatCapacity/feedback)/omega;
        const double damping = feedback/std::hypot(feedback,omega*heatCapacity);
        const double anomaly = (dailyInsolation(config_,lat,seconds-lag)-annual)*(1-config_.albedo)*damping/feedback;
        seaTemperature = clamp(equilibrium + (annualMean ? 0 : anomaly), 180.0, 340.0);
        meanSeaTemperature=clamp(equilibrium,180.0,340.0);
    }
    if (modules_.enabled(Module::Atmosphere)) {
        const auto air = standardAtmosphere(height, seaTemperature, 101325, config_.radius, config_.gravity);
        s.temperature = air.temperature; s.pressure = air.pressure; s.density = air.density;
    } else {
        // Air temperature and pressure are undefined/zero in a vacuum.
        s.temperature = std::numeric_limits<double>::quiet_NaN();
    }
    if (modules_.enabled(Module::Climate)) s.precipitation=annualRainfall(p);
    // Biomes describe the long-term habitat. Winter changes snow and weather,
    // not a forest into tundra. Atmospheric lapse layers are linear in surface T.
    const double biomeTemperature=s.temperature+meanSeaTemperature-seaTemperature;
    if (s.ocean) s.biome = Biome::Ocean;
    else if (modules_.enabled(Module::Biomes)) {
        if(s.wetness>.3) s.biome=terrain.type==Landform::Wetland || s.waterDepth<.08 ? Biome::Wetland : Biome::Freshwater;
        else if(s.freshwater) s.biome=Biome::Freshwater;
        else if(s.sand>.25) s.biome=Biome::Beach;
        else if (biomeTemperature < permanentIceTemperature) s.biome = Biome::Ice;
        else if (s.elevation>2000 && biomeTemperature<281.15 && s.precipitation>350) s.biome=Biome::AlpineMeadow;
        else if (biomeTemperature < 277.15) s.biome = Biome::Tundra;
        else if (s.precipitation < 280) s.biome = Biome::Desert;
        else if (s.precipitation < 800) s.biome = Biome::Grassland;
        else if (biomeTemperature > 294 && s.precipitation > 1550) s.biome = Biome::Rainforest;
        else if (biomeTemperature<282.15) s.biome=Biome::BorealForest;
        else if (biomeTemperature<295 && s.precipitation>1050) s.biome=Biome::TemperateRainforest;
        else s.biome = Biome::Forest;
    }
    return s;
}
Color World::color(const Sample& s) const {
    switch(s.biome) {
        case Biome::Ocean: return {0.035f,0.20f,0.30f};
        case Biome::Ice: return {0.80f,0.87f,0.85f};
        case Biome::Tundra: return {0.37f,0.40f,0.31f};
        case Biome::Desert: return {0.66f,0.52f,0.32f};
        case Biome::Grassland: return {0.40f,0.45f,0.24f};
        case Biome::Forest: return {0.20f,0.33f,0.22f};
        case Biome::Rainforest: return {0.13f,0.29f,0.20f};
        case Biome::BorealForest: return {.17f,.29f,.24f};
        case Biome::TemperateRainforest: return {.14f,.30f,.20f};
        case Biome::AlpineMeadow: return {.39f,.45f,.28f};
        case Biome::Wetland: return {.25f,.32f,.15f};
        case Biome::Freshwater: return {.16f,.29f,.24f};
        case Biome::Beach: return {.72f,.64f,.44f};
        default: return {0.46f,0.43f,0.38f};
    }
}
Vec3 World::findLand() const {
    Vec3 best{1,0,0};
    double bestScore = -1e20;
    for (int i=0; i<1500; ++i) {
        const double y = 1 - 2*(i+0.5)/1500;
        const Vec3 p = direction(std::asin(y), i*pi*(3-std::sqrt(5.0)));
        const double h = elevation(p);
        if (h > config_.seaLevel+10 && h < config_.seaLevel+1800) {
            const double score = -std::abs(h-config_.seaLevel-220)-600*std::abs(y-0.35);
            if (score > bestScore) { bestScore = score; best = p; }
        }
    }
    return best;
}
} // namespace planet
