#pragma once
#include "planet/flora.hpp"
#include <vector>

namespace planet {
enum class DetailKind { Rock, Tree, Shrub, Grass };
struct SurfaceObject {
    std::uint64_t id{};
    DetailKind kind{};
    Vec3 up{};
    double elevation{}, height{}, radius{}, angle{};
    bool evergreen{};
    Species species=Species::None;
    double suitability=0;
    PlantState plant;
    FlowerCycle flowerCycle;
    FlowerState flowers;
    double waterDepth=0; // reference depth at the fixed root; floating leaves use this offset
    float competition=0; // establishment shade from neighbouring canopy stems, 0..1
    bool recruit=false; // starts in the young cohort and ages on the shared flora clock
    Rock lithology=Rock::Granite;
    float moss=0; // potential coverage on a sheltered upper face
    std::uint64_t stoneGroup=0; // the anchor stone's ID, zero for a solitary stone
    double crownCompetition() const;
    double collisionRadius() const;
    double collisionHeight() const;
    unsigned lianas() const;
    bool castsSurfaceShadow() const {return !plantTraits(species).aquatic || height>waterDepth+.02;}
};
// A finite spherical neighbourhood. Coordinates, identity and shape depend on
// seed and fixed cube-face cells, never on the observer or query order.
// Radius is limited to 600 m to bound work and memory; ground cover to 80 m.
std::vector<SurfaceObject> surfaceObjects(const World& world, Vec3 center,
                                        double radius, bool groundCover=true,const Flora* flora=nullptr);
// Fixed sites include dormant seeds. Geometry caches can age these without
// regenerating the planet or moving roots as the observer moves.
std::vector<SurfaceObject> surfaceSites(const World& world,Vec3 center,double radius,bool groundCover=true);
struct TreeProxySite {SurfaceObject tree;float weight;int stride;bool woodland=false;};
double treeModelRange(const SurfaceObject& tree);
class DistantTreeCatalogue {
public:
    DistantTreeCatalogue(const World& world,Vec3 center);
    bool covers(const World& world,Vec3 observer) const;
    std::vector<TreeProxySite> visible(Vec3 observer,bool nearModels) const;
private:
    Config config_;
    Vec3 center_;
    unsigned modules_;
    std::array<std::vector<TreeProxySite>,5> sites_;
};
SurfaceObject grownObject(SurfaceObject site,const Flora* flora=nullptr);
Landmark findGrove(const World& world);
Landmark findForest(const World& world,Biome biome,double seconds=79*86400);
Landmark findMeadow(const World& world);
} // namespace planet
