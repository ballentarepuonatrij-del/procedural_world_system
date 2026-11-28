#pragma once
#include "planet/terrain_mesh.hpp"

namespace planet {
inline constexpr int treeTileSize=128,treeAtlasTiles=4;
unsigned treeSilhouette(Species species);
std::vector<LeafPixel> makeTreeAtlas();
}
