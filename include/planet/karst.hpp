#pragma once
#include "planet/landforms.hpp"
#include <vector>

namespace planet {
struct CavePassage {
    CaveNode a,b;
    double dx,dz,inverseLengthSquared,minX,maxX,minZ,maxZ;
};
// A pair shares a drip point. Lengths are measured from the bare rock surface.
struct Calcite {
    std::uint64_t id;
    double x,z,floor,ceiling,lower,upper,lowerRadius,upperRadius;
};
struct CaveRoute { CaveNode start,end; std::size_t first,count; };
struct Karst {
    CaveNode doline{},shaft{};
    double shaftRadius{},phase{},crossPhase{};
    std::vector<CaveRoute> routes;
    std::vector<CavePassage> passages;
    static constexpr int bin=24,binX=-7,binZ=-4,binColumns=12,binRows=17;
    std::array<std::vector<unsigned short>,binColumns*binRows> passageBins;
    std::vector<Calcite> calcite;
    static constexpr int cell=6,firstX=-25,firstZ=-15,columns=44,rows=66;
    std::array<short,columns*rows> depositIndex{}; // index plus one; zero is empty
    double surface(double x,double z) const;
    double skylight(double x,double z) const;
    CaveColumn column(double x,double z,double base) const;
    void obstruct(CaveColumn& c,double x,double z) const;
};
void generateKarst(CaveSite& site);
// Boot positions along a line laid over the lip and down the open shaft. Y is ASL.
struct CaveRope {
    std::array<Vec3,4> points;
    double length() const;
    Vec3 at(double distance) const;
    double nearest(Vec3 point) const;
};
CaveRope shaftRope(const CaveSite& site);
struct TerrainMesh;
void appendCalcite(TerrainMesh& mesh,const CaveSite& site);
} // namespace planet
