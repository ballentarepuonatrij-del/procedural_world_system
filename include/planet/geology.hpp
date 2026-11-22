#pragma once
#include "planet/math.hpp"
#include <string_view>

namespace planet {
enum class PlateBoundary { Interior, Convergent, Divergent, Transform };
enum class CrustKind { Oceanic, Transitional, Continental };
enum class Rock { Basalt, Gabbro, Granite, Gneiss, Sandstone, Shale, Limestone, Peridotite };
std::string_view boundaryName(PlateBoundary boundary);
std::string_view crustName(CrustKind crust);
std::string_view rockName(Rock rock);
Color rockBaseColor(Rock rock);
std::uint64_t sedimentSequenceSeed(std::uint64_t worldSeed);
struct SedimentaryBed {
    double offset,composition,brightness; // contact displacement in bed spacings, facies percentile, albedo multiplier
};
SedimentaryBed sedimentaryBed(std::uint64_t sequenceSeed,std::int64_t index);

struct Tectonics {
    unsigned plate=0,neighbor=0; // stable one-based plate IDs
    PlateBoundary boundary=PlateBoundary::Interior;
    CrustKind crust=CrustKind::Oceanic;
    Vec3 velocity{}; // tangential cm/year at the observation point
    double boundaryDistance=0,belt=0,closing=0,shear=0; // metres, 0..1, cm/year, cm/year
    double continentalFraction=0,shortening=0,thickness=0; // crustal thickness in metres
};
Color tectonicMapColor(const Tectonics& tectonics);
Color boundaryColor(PlateBoundary boundary);
struct RockSample {Rock rock{};Color color{};};
struct Bedding {
    float position=-2048,carbonate=0,brightness=1;
};
struct GeologyColumn {
    Tectonics tectonics;
    double surface=0,basement=0; // elevations above the planetary datum, metres
    double bedSpacing=28,carbonate=0;
    std::uint64_t sequenceSeed=0;
    double moho() const {return surface-tectonics.thickness;}
    double sedimentThickness() const {return std::max(0.,surface-basement);}
    RockSample rockAt(double elevation) const;
    Bedding bedding(double elevation,double brightness=1) const {
        return {static_cast<float>((std::min(elevation,surface)-basement)/bedSpacing),
                static_cast<float>(carbonate),static_cast<float>(brightness)};
    }
};
} // namespace planet
