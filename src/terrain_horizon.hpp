#pragma once
#include "planet/terrain_mesh.hpp"

namespace planet {
struct HorizonEdgeVertex {double coordinate;std::size_t water;TerrainVertex ground;};
using HorizonEdges=std::array<std::vector<HorizonEdgeVertex>,4>;
void refineRiverTerrain(const World& world,const Hydrology& water,TerrainMesh& mesh,double seconds,double maturity);
void partitionTerrain(TerrainMesh& mesh);
Color distantForestColor(Color soil,const Sample& sample,double range,double snow,double maturity);
void seatDistantTrees(TerrainMesh& mesh,const World& world,std::span<const TreeProxySite> sites,const Flora* flora,double aboveGround);
void extendTerrainHorizon(const World& world,const Hydrology& water,TerrainMesh& mesh,double seconds,
                          Vec3 face,Vec3 right,Vec3 down,double cx,double cy,double half,double maturity,const HorizonEdges& boundary);
}
