#pragma once
#include "planet/hydrology.hpp"
#include "planet/rivers.hpp"
#include "planet/footing.hpp"
#include "planet/stones.hpp"
#include "planet/materials.hpp"
#include "planet/grass.hpp"
#include "planet/foliage.hpp"
#include "planet/surface_pick.hpp"

namespace planet {
// CPU-only scene data. A worker owns copies of World/Hydrology; OpenGL upload
// and adoption of this complete snapshot stay on the window thread.
struct TerrainVertex {Vec3 position,normal;Color color;double u,v;SurfaceMaterial material{};float skyView=1,snowDepth=0;};
struct GridVertex {Vec3 position;float alpha;};
struct SurfaceWaterVertex {Vec3 up,position;double altitude;bool available,river;double spacing;bool inland=false,wetland=false;double level=0;};
struct PlantSite {SurfaceObject object;Vec3 base;double snowDepth=0;Vec3 supportNormal{};};
class CanopyCover {
public:
    void addTree(Vec3 base,double radius);
    float skyView(double x,double z) const;
    bool empty() const {return transmission_.empty();}
private:
    static constexpr int cells=129,spacing=2;
    std::vector<unsigned char> transmission_;
};
struct PlantMesh {
    PickMesh picks;
    std::vector<FoliageVertex> vertices,moving;
    std::vector<StoneVertex> stones;
    std::vector<FoliageBatch> staticBatches,movingBatches,stoneBatches;
    std::vector<FoliageRoot> foliage;
    std::vector<FoliageRange> ranges;
    std::size_t leafVertices=0;
    std::vector<Triangle> casters;
    std::optional<SurfaceObject> focus;
    std::size_t objects=0,plants=0,marine=0,freshwater=0,species=0,flowering=0,budding=0,seedHeads=0,trees=0,lianaHosts=0;
    double heightSum=0,maximumHeight=0;
};
PlantMesh makePlantMesh(std::span<const PlantSite> sites,Vec3 anchor,Vec3 east,Vec3 north,double radius,const Flora& flora);
struct TreeCard {Vec3 base;float width,height,opacity,shade;unsigned tile;bool mirrored=false;};
struct TerrainBatch {std::size_t first,count;Vec3 center;double radius;};
struct TerrainMesh {
    Vec3 anchor,east,north;
    CanopyCover canopy;
    FootingSurface footing;
    PickMesh picks;
    std::size_t horizonTriangles=0;
    std::vector<TreeCard> treeCards;
    std::shared_ptr<const DistantTreeCatalogue> treeCatalogue;
    double canopyAge=0;
    bool youngFlora=false,canopySites=false;
    double spacing=2,eyeHeight=0,seconds=0;
    std::uint64_t waterRevision=0,waterSteps=0,snowRevision=0;
    std::vector<TerrainVertex> terrain,caves;
    std::vector<std::uint32_t> drawOrder;
    std::vector<TerrainBatch> batches;
    std::vector<GridVertex> grid;
    std::vector<Triangle> casters;
    std::vector<SurfaceWaterVertex> waterVertices;
    std::vector<std::array<std::size_t,3>> waterTriangles;
    std::vector<PlantSite> plants;
    std::vector<GrassRoot> grass;
    std::vector<std::pair<std::size_t,std::size_t>> rivers;
    std::vector<RiverStrip> riverStrips;
};
double terrainSpacing(const World& world,Vec3 observer,double altitude,double minimumStep=2);
TerrainMesh makeTerrainMesh(const World& world,const Hydrology& water,Vec3 observer,double altitude,double seconds,double minimumStep=2,const Flora* flora=nullptr,
                            std::shared_ptr<const DistantTreeCatalogue> catalogue={});
} // namespace planet
