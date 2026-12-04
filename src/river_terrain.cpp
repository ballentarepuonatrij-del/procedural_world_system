#include "terrain_horizon.hpp"
#include <map>

namespace planet {
namespace {
// A water row locates the actual meander, even when no corner of the original
// terrain triangle falls in its bed. Only edges near those rows need more samples.
struct ChannelRow {double x,z,radius,step;};
class RiverCorridor {
    double cell_=128;
    std::unordered_map<std::uint64_t,std::vector<ChannelRow>> cells_;
    int bin(double x) const {return static_cast<int>(std::floor(x/cell_));}
    static std::uint64_t key(int x,int z) {
        return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x))<<32)|static_cast<std::uint32_t>(z);
    }
    double xmin_=1e30,xmax_=-1e30,zmin_=1e30,zmax_=-1e30;
public:
    explicit RiverCorridor(const TerrainMesh& mesh) {
        for(const auto& strip:mesh.riverStrips) {
            const auto& v=strip.rows.back().vertices;
            cell_=std::max(cell_,(v[strip.columns-1].lateral-v[0].lateral)/8);
        }
        for(const auto& strip:mesh.riverStrips) for(const auto& row:strip.rows) {
            const auto& a=row.vertices[0];const auto& b=row.vertices[strip.columns-1];
            const double width=b.lateral-a.lateral;
            const auto p=(a.base+b.base)*.5;
            const double range=length(p-Vec3{0,mesh.eyeHeight,0});
            if(range>clamp(width*310.,700.,14000.)) continue;
            const bool bar=strip.columns==8 && row.vertices[4].lateral-row.vertices[3].lateral>.01;
            const double step=std::max({.7,range*.004,width*(bar ? .095 : .40)});
            const double margin=.58*width+.65*step;
            xmin_=std::min(xmin_,p.x-margin);xmax_=std::max(xmax_,p.x+margin);
            zmin_=std::min(zmin_,p.z-margin);zmax_=std::max(zmax_,p.z+margin);
            for(int z=bin(p.z-margin);z<=bin(p.z+margin);++z)
                for(int x=bin(p.x-margin);x<=bin(p.x+margin);++x)
                    cells_[key(x,z)].push_back({p.x,p.z,margin,step});
        }
    }
    bool empty() const {return cells_.empty();}
    bool split(Vec3 a,Vec3 b) const {
        const double x=(a.x+b.x)*.5,z=(a.z+b.z)*.5;
        const double span=std::hypot(a.x-b.x,a.z-b.z),half=.5*span;
        if(x+half<xmin_ || x-half>xmax_ || z+half<zmin_ || z-half>zmax_) return false;
        for(int j=bin(std::max(z-half,zmin_));j<=bin(std::min(z+half,zmax_));++j)
            for(int i=bin(std::max(x-half,xmin_));i<=bin(std::min(x+half,xmax_));++i) {
                const auto it=cells_.find(key(i,j));
                if(it==cells_.end()) continue;
                for(const auto& r:it->second) {
                    const double dx=r.x-x,dz=r.z-z,reach=half+r.radius;
                    if(span>r.step && dx*dx+dz*dz<reach*reach) return true;
                }
            }
        return false;
    }
};
}
void refineRiverTerrain(const World& world,const Hydrology& water,TerrainMesh& mesh,double seconds,double maturity) {
    if(mesh.riverStrips.empty()) return;
    const RiverCorridor corridor(mesh);
    if(corridor.empty()) return;
    const double radius=world.config().radius;
    const bool biomes=world.modules().enabled(Module::Biomes);
    std::map<std::pair<int,int>,TerrainVertex> cache;
    const auto midpoint=[&](const TerrainVertex& a,const TerrainVertex& b) {
        const Vec3 mid=(a.position+b.position)*.5;
        const auto key=std::pair{static_cast<int>(std::lround(mid.x*100)),static_cast<int>(std::lround(mid.z*100))};
        const auto it=cache.find(key);if(it!=cache.end()) return it->second;
        const Vec3 up=normalized(mesh.anchor*(radius+mid.y)+mesh.east*mid.x+mesh.north*mid.z);
        const auto s=world.sample(up,seconds);const auto ground=water.sample(up);
        const double h=water.ground(world,up,s.elevation),snow=water.snow.depth(up,s);
        const Vec3 global=up*(radius+h),offset=global+up*snow-mesh.anchor*radius;
        const Vec3 normal=normalized(a.normal+b.normal);
        const auto mat=surfaceMaterial(s,global,dot(mesh.east*normal.x+mesh.anchor*normal.y+mesh.north*normal.z,up),
                                       snow,ground,world.config().seed,biomes,0,&world);
        TerrainVertex v{{dot(offset,mesh.east),dot(offset,mesh.anchor),dot(offset,mesh.north)},normal,
            distantForestColor(mat.albedo,s,std::hypot(mid.x,mid.z),snow,maturity),
            (global.x+global.z)*.25,(global.y+global.z*.37)*.25,mat.surface,(a.skyView+b.skyView)*.5f,static_cast<float>(snow)};
        cache.emplace(key,v);return v;
    };
    std::vector<TerrainVertex> refined;refined.reserve(mesh.terrain.size());
    // Each edge makes its own decision from its two endpoints. Adjacent triangles
    // therefore use the same midpoints across both the local mesh and horizon rings.
    const auto append=[&](auto&& self,const TerrainVertex& a,const TerrainVertex& b,const TerrainVertex& c)->void {
        const bool ab=corridor.split(a.position,b.position),bc=corridor.split(b.position,c.position),ca=corridor.split(c.position,a.position);
        if(!ab && !bc && !ca) {refined.insert(refined.end(),{a,b,c});return;}
        if(ab && bc && ca) {
            const auto x=midpoint(a,b),y=midpoint(b,c),z=midpoint(c,a);
            self(self,a,x,z);self(self,x,b,y);self(self,z,y,c);self(self,x,y,z);return;
        }
        // Rotate so the split edge is first and an unsplit edge is last.
        const std::array corners{&a,&b,&c};
        const unsigned first=(ab && !ca) ? 0U : (bc && !ab) ? 1U : 2U;
        const auto& p=*corners[first];const auto& q=*corners[(first+1)%3];const auto& r=*corners[(first+2)%3];
        const auto x=midpoint(p,q);
        if((ab && bc) || (bc && ca) || (ca && ab)) {
            const auto y=midpoint(q,r);
            self(self,x,q,y);self(self,p,x,y);self(self,p,y,r);
        } else {self(self,p,x,r);self(self,x,q,r);}
    };
    const auto horizonStart=mesh.terrain.size()-3*mesh.horizonTriangles;
    std::size_t inner=0;
    for(std::size_t i=0;i<mesh.terrain.size();i+=3) {
        if(i==horizonStart) inner=refined.size();
        append(append,mesh.terrain[i],mesh.terrain[i+1],mesh.terrain[i+2]);
    }
    mesh.horizonTriangles=(refined.size()-inner)/3;mesh.terrain=std::move(refined);
}
}
