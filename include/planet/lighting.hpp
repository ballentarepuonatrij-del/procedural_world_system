#pragma once
#include "planet/model.hpp"
#include <vector>

namespace planet {
struct SkyConditions {
    bool atmosphere=true;
    double altitude=0,cloudWater=0,sunCloudWater=0,rainMmH=0;
    std::optional<double> moonCloudWater;
};
struct Moon {
    Vec3 direction{};
    double elevation=0,angularRadius=0,illuminated=0;
};
Moon moonPosition(const Config& config,Vec3 observer,double altitude,double seconds);
struct Lighting {
    Vec3 sun{},up{},solarTangent{};
    Moon moon{};
    double elevation=0,horizon=0,angularRadius=0,daylight=0,twilight=0,night=0;
    double direct=0,cloudCover=0,starVisibility=0,starlightLux=0,airDensity=1;
    double sunLux=0,skyLux=0,moonLux=0,moonTransmission=0;
    Color sunlight{},moonlight{},ambient{},zenith{},horizonColor{},cloudColor{};
};
struct DirectLight {Vec3 direction;Color color;bool lunar;};
DirectLight mainLight(const Lighting& light);
double siderealAngle(const Config& config,double seconds);
Vec3 inertialToPlanet(Vec3 direction,const Config& config,double seconds);
double relativeAirMass(double elevationRadians);
Lighting lighting(const Config& config,Vec3 observer,double seconds,const SkyConditions& conditions={});
Color skyColor(const Lighting& light,Vec3 viewDirection);
// The sky dome, fog and reflected water sample the same scattering field.
class SkyTable {
public:
    void update(const Lighting& light);
    Color sample(const Lighting& light,Vec3 unitDirection) const;
private:
    static constexpr int heights=33,azimuths=41;
    std::array<Color,heights*azimuths> colors_{};
    std::optional<std::array<int,13>> key_;
};
class EyeAdaptation {
public:
    double update(double illuminanceLux,double realSeconds);
    double gain() const {return std::exp2(stops_.value_or(0));}
private:
    std::optional<double> stops_;
};
Color exposedColor(Color color,double gain);
enum class SkyScene { Day, Dusk, Moonlit, Moonless };
std::optional<SkyScene> skyScene(std::string_view name);
double skySceneTime(const Config& config,Vec3 observer,double referenceSeconds,SkyScene scene);
struct Star { Vec3 inertialDirection; double magnitude; Color color; };
std::vector<Star> starCatalog(std::uint64_t seed,unsigned count=4096);
double solarHourTime(const Config& config,Vec3 observer,double referenceSeconds,double hour);
} // namespace planet
