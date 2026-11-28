#include "terrain_horizon.hpp"
#include "planet/rivers.hpp"

namespace planet {
Color distantForestColor(Color soil,const Sample& sample,double range,double snow,double maturity) {
    if(!forestBiome(sample.biome) || sample.ocean || sample.freshwater || range<1800 || maturity<=0) return soil;
    const double foliage=.68*maturity*smoothstep(1800,9500,range)*smoothstep(267,277,sample.temperature);
    const double cover=smoothstep(.01,.18,snow);
    const Color crown{static_cast<float>(.12+.43*cover),static_cast<float>(.21+.39*cover),static_cast<float>(.125+.47*cover)};
    return {static_cast<float>(mix(soil.r,crown.r,foliage)),static_cast<float>(mix(soil.g,crown.g,foliage)),static_cast<float>(mix(soil.b,crown.b,foliage))};
}
// Each display list covers a compact piece of the planet. Both the ordinary
// draw and the stencil receiver pass can reject off-screen pieces. Retain the
// original mesh order for water indices, rooting vegetation and CPU queries.
void partitionTerrain(TerrainMesh& mesh) {
    constexpr unsigned sectors=12, shells=16;
    std::array<std::vector<std::uint32_t>,sectors*shells> regions;
    for(std::size_t i=0;i<mesh.terrain.size();i+=3) {
        const auto center=(mesh.terrain[i].position+mesh.terrain[i+1].position+mesh.terrain[i+2].position)/3.;
        const double distance=std::max({std::abs(center.x),std::abs(center.z),64.});
        const auto shell=static_cast<unsigned>(clamp(std::ilogb(distance)-6,0,static_cast<int>(shells)-1));
        const double angle=std::atan2(center.z,center.x)/tau+.5;
        const auto sector=std::min(sectors-1,static_cast<unsigned>(angle*sectors));
        regions[shell*sectors+sector].push_back(static_cast<std::uint32_t>(i));
    }
    mesh.drawOrder.reserve(mesh.terrain.size()/3);
    for(const auto& region:regions) {
        for(std::size_t first=0;first<region.size();first+=1024) {
            const auto end=std::min(first+1024,region.size());
            Vec3 low=mesh.terrain[region[first]].position,high=low;
            const auto offset=mesh.drawOrder.size();
            for(auto i=first;i<end;++i) {
                const auto index=region[i];mesh.drawOrder.push_back(index);
                for(unsigned j=0;j<3;++j) {
                    const auto p=mesh.terrain[index+j].position;
                    low={std::min(low.x,p.x),std::min(low.y,p.y),std::min(low.z,p.z)};
                    high={std::max(high.x,p.x),std::max(high.y,p.y),std::max(high.z,p.z)};
                }
            }
            mesh.batches.push_back({offset,end-first,(high+low)*.5,length(high-low)*.5});
        }
    }
}
void extendTerrainHorizon(const World& world,const Hydrology& water,TerrainMesh& mesh,double seconds,
                          Vec3 face,Vec3 right,Vec3 down,double cx,double cy,double half,double maturity,const HorizonEdges& boundary) {
    struct Node {TerrainVertex ground;Sample sample;double snow;std::size_t water;};
    struct EdgePoint {double t;std::size_t node;};
    using Edge=std::vector<EdgePoint>;
    std::array<Edge,4> previous;
    std::vector<Node> nodes;
    std::vector<std::array<std::size_t,3>> faces;
    for(std::size_t side=0;side<4;++side) {
        const auto& edge=boundary[side];
        for(const auto& v:edge) {
            const double t=(v.coordinate-edge.front().coordinate)/(edge.back().coordinate-edge.front().coordinate);
            previous[side].push_back({t,nodes.size()});
            nodes.push_back({v.ground,{},0,v.water});
        }
    }
    const auto boundaryCount=nodes.size();
    const double radius=world.config().radius;
    const bool oceans=world.modules().enabled(Module::Ocean),inland=world.modules().enabled(Module::InlandWaters);
    const bool biomes=world.modules().enabled(Module::Biomes);
    const auto vertex=[&](double x,double y,double spacing) {
        const auto up=normalized(face*radius+right*x+down*y);
        const auto sample=world.sample(up,seconds);
        const double snow=water.snow.depth(up,sample);
        const auto global=up*(radius+sample.elevation+snow),p=global-mesh.anchor*radius;
        const Vec3 local{dot(p,mesh.east),dot(p,mesh.anchor),dot(p,mesh.north)};
        const auto index=nodes.size(),wet=mesh.waterVertices.size();
        nodes.push_back({{local,{},{},(global.x+global.z)*.25,(global.y+global.z*.37)*.25},sample,snow,wet});
        const bool channel=sample.freshwater && world.modules().enabled(Module::Rivers) && world.waterNetwork()->sample(up).wet;
        mesh.waterVertices.push_back({up,local,sample.elevation,oceans || inland,channel,spacing,sample.inland,sample.landform==Landform::Wetland,sample.waterLevel});
        return index;
    };
    const auto triangle=[&](std::size_t a,std::size_t b,std::size_t c) {
        const auto pa=nodes[a].ground.position,pb=nodes[b].ground.position,pc=nodes[c].ground.position;
        const auto n=cross(pb-pa,pc-pa);
        const auto shadowRange=[](Vec3 p){return p.x*p.x+p.z*p.z<1200.*1200.;};
        if(shadowRange(pa) && shadowRange(pb) && shadowRange(pc)) mesh.casters.push_back({pa,pb,pc});
        faces.push_back({a,b,c});
        for(auto i:{a,b,c}) if(i>=boundaryCount) nodes[i].ground.normal+=n;
        if(oceans || inland) mesh.waterTriangles.push_back({nodes[a].water,nodes[b].water,nodes[c].water});
    };
    // A perimeter is shared by the bands on both sides. Merge the ordered
    // vertices on each edge, including the irregular river/cave grid at the inner seam.
    for(double reach=half;reach<262144;reach*=2) {
        // Globally aligned powers of two keep distant peaks stationary when the camera moves.
        const double step=std::max(mesh.spacing,reach/(mesh.spacing<=16 && reach<32768 ? 16. : 8.));
        const int rows=static_cast<int>(std::lround(reach/step));
        for(int row=1;row<=rows;++row) {
            const double r=reach+row*step;
            const double x0=std::floor((cx-r)/step)*step,x1=std::ceil((cx+r)/step)*step;
            const double y0=std::floor((cy-r)/step)*step,y1=std::ceil((cy+r)/step)*step;
            const std::array xs{x0,x1,x1,x0},ys{y0,y0,y1,y1};
            std::array<std::size_t,4> corners{};
            for(std::size_t k=0;k<4;++k) corners[k]=vertex(xs[k],ys[k],step);
            std::array<Edge,4> next;
            for(std::size_t k=0;k<4;++k) {
                const auto end=(k+1)%4;
                const int count=static_cast<int>(std::lround((std::abs(xs[end]-xs[k])+std::abs(ys[end]-ys[k]))/step));
                auto& edge=next[k];edge.reserve(static_cast<std::size_t>(count+1));
                const double dx=(xs[end]-xs[k])/count,dy=(ys[end]-ys[k])/count;
                edge.push_back({0,corners[k]});
                for(int j=1;j<count;++j) {
                    const auto t=static_cast<double>(j)/count;
                    edge.push_back({t,vertex(xs[k]+j*dx,ys[k]+j*dy,step)});
                }
                edge.push_back({1,corners[end]});
                const auto& inner=previous[k];std::size_t i=0,j=0;
                while(i+1<inner.size() || j+1<edge.size()) {
                    if(j+1==edge.size() || (i+1<inner.size() && inner[i+1].t<=edge[j+1].t)) {
                        triangle(inner[i].node,inner[i+1].node,edge[j].node);++i;
                    } else {triangle(inner[i].node,edge[j+1].node,edge[j].node);++j;}
                }
            }
            previous=std::move(next);
        }
    }
    for(std::size_t i=boundaryCount;i<nodes.size();++i) {
        auto& v=nodes[i];auto& g=v.ground;
        const auto& wet=mesh.waterVertices[v.water];
        g.normal=normalized(g.normal);
        const Vec3 worldNormal=mesh.east*g.normal.x+mesh.anchor*g.normal.y+mesh.north*g.normal.z;
        const auto mat=surfaceMaterial(v.sample,wet.up*(radius+v.sample.elevation),dot(worldNormal,wet.up),v.snow,{},world.config().seed,biomes,false,&world);
        g.color=distantForestColor(mat.albedo,v.sample,std::hypot(g.position.x,g.position.z),v.snow,maturity);g.material=mat.surface;
    }
    mesh.horizonTriangles=faces.size();
    mesh.terrain.reserve(mesh.terrain.size()+3*faces.size());
    for(const auto& t:faces) for(const auto i:t) mesh.terrain.push_back(nodes[i].ground);
}
}
