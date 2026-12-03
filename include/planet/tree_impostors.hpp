#pragma once
#include "planet/terrain_mesh.hpp"

namespace planet {
inline constexpr int treeTileSize=128,treeAtlasTiles=4;
struct TreeSpriteBounds {double left=1,right=0,bottom=1,top=0;};
using TreeSpriteRegions=std::array<TreeSpriteBounds,treeAtlasTiles*treeAtlasTiles>;
unsigned treeSilhouette(Species species);
std::vector<LeafPixel> makeTreeAtlas();
}
