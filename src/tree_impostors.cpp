#include "planet/tree_impostors.hpp"
#include "terrain_horizon.hpp"

namespace planet {
unsigned treeSilhouette(Species species) {
    if(coniferSpecies(species)) return 0;
    if(species==Species::Birch || species==Species::Alder) return 1;
    if(tropicalCanopy(species) || species==Species::Acacia) return 3;
    return 2;
}
std::vector<LeafPixel> makeTreeAtlas() {
    constexpr int tile=treeTileSize,size=tile*treeAtlasTiles;
    std::vector<LeafPixel> pixels(size*size);const auto leaves=makeLeafAtlas();
    constexpr std::array types{Species::Spruce,Species::Birch,Species::Oak,Species::Kapok};
    const auto pixel=[&](unsigned k,int x,int y)->LeafPixel& {return pixels[(static_cast<int>(k/4)*tile+y)*size+static_cast<int>(k%4)*tile+x];};
    for(unsigned k=0;k<8;++k) {
        SurfaceObject tree{};tree.id=hash64(k+1729);tree.kind=DetailKind::Tree;tree.species=types[k%4];
        tree.height=plantTraits(tree.species).height;tree.radius=tree.height*plantTraits(tree.species).widthRatio;
        tree.competition=k>=4 ? .88f : 0.f;
        tree.evergreen=coniferSpecies(tree.species);tree.plant.size=tree.plant.foliage=1;tree.plant.stage=GrowthStage::Mature;
        std::vector<double> depth(tile*tile,-1e30);
        for(const auto& face:detailMesh(tree,{},{0,1,0},{1,0,0},false,true)) {
            const auto project=[&](Vec3 p){return Vec3{(.5+p.x/(3.2*tree.radius))*(tile-4)+2,p.y/(1.20*tree.height)*(tile-4)+2,p.z};};
            const auto a=project(face.triangle.a),b=project(face.triangle.b),c=project(face.triangle.c);
            const double det=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);if(std::abs(det)<1e-10) continue;
            const auto n=normalized(cross(face.triangle.b-face.triangle.a,face.triangle.c-face.triangle.a));
            const double light=.68+.32*std::abs(dot(n,normalized(Vec3{-.45,.70,.55})));
            for(int y=std::max(1,static_cast<int>(std::floor(std::min({a.y,b.y,c.y}))));y<=std::min(tile-2,static_cast<int>(std::ceil(std::max({a.y,b.y,c.y}))));++y)
                for(int x=std::max(1,static_cast<int>(std::floor(std::min({a.x,b.x,c.x}))));x<=std::min(tile-2,static_cast<int>(std::ceil(std::max({a.x,b.x,c.x}))));++x) {
                    const double dx=x+.5-a.x,dy=y+.5-a.y;
                    const double v=(dx*(c.y-a.y)-dy*(c.x-a.x))/det,w=((b.x-a.x)*dy-(b.y-a.y)*dx)/det,u=1-v-w;
                    const double z=u*a.z+v*b.z+w*c.z;if(u<0 || v<0 || w<0 || z<=depth[y*tile+x]) continue;
                    const auto texel=[&](float LeafUV::*member) {return clamp(static_cast<int>((u*(face.uv[0].*member)+v*(face.uv[1].*member)+w*(face.uv[2].*member))*leafAtlasSize),0,leafAtlasSize-1);};
                    const auto leaf=leaves[texel(&LeafUV::v)*leafAtlasSize+texel(&LeafUV::u)];if(leaf[3]<87) continue;
                    const auto channel=[&](float color,int i){return static_cast<std::uint8_t>(clamp(color*light*leaf[static_cast<std::size_t>(i)],0.,255.));};
                    pixel(k,x,y)={channel(face.color.r,0),channel(face.color.g,1),channel(face.color.b,2),255};depth[y*tile+x]=z;
                }
        }
    }
    // A distant stand reuses the same crowns at different heights and offsets.
    for(unsigned k=8;k<16;++k) for(unsigned n=0;n<9;++n) {
        const auto h=hash64(k*31+n);
        const double height=.58+.36*randomUnit(h),width=.22+.19*randomUnit(h+1),center=.08+.84*(n+randomUnit(h+2))/9;
        for(int y=2;y<tile-2;++y) for(int x=2;x<tile-2;++x) {
            const double u=((x+.5)/tile-center)/width+.5,v=(y+.5)/(tile*height);
            if(u<=0 || u>=1 || v>=1) continue;
            const auto c=pixel(k%4+(n%2)*4,static_cast<int>(u*tile),static_cast<int>(v*tile));
            if(c[3]) pixel(k,x,y)=c;
        }
    }
    return pixels;
}
void seatDistantTrees(TerrainMesh& mesh,const World& world,std::span<const TreeProxySite> sites,const Flora* flora,double aboveGround) {
    if(sites.empty()) return;
    constexpr int size=144,step=176;
    std::vector<int> first(size*size,-1),next;
    std::vector<bool> seated;
    const auto cell=[](double v){return clamp(static_cast<int>(std::floor(v/step))+size/2,0,size-1);};
    const double radius=world.config().radius,altitudeFade=1-smoothstep(3800,10000,aboveGround);
    for(const auto& site:sites) {
        const auto tree=grownObject(site.tree,flora);if(tree.height<1.1 || tree.plant.foliage<.04) continue;
        const auto p=tree.up*(radius+tree.elevation)-mesh.anchor*radius;
        const Vec3 base{dot(p,mesh.east),dot(p,mesh.anchor),dot(p,mesh.north)};
        const bool stand=site.stride>1 && site.woodland;
        const double distance=std::max(1.,length(tree.up-mesh.anchor)*radius);
        const double coverage=stand ? 1. : smoothstep(.0012,.0038,2*tree.radius/distance);
        if(coverage*site.weight*altitudeFade<.005) continue;
        const unsigned tile=treeSilhouette(tree.species)+4*static_cast<unsigned>(tree.crownCompetition()>.35+.28*randomUnit(tree.id+784))+(stand ? 8U : 0U);
        const double width=stand ? std::max(tree.radius*3.2,site.stride*25.) : tree.radius*3.2;
        const int index=cell(base.z)*size+cell(base.x);
        next.push_back(first[index]);first[index]=static_cast<int>(mesh.treeCards.size());seated.push_back(false);
        mesh.treeCards.push_back({base,static_cast<float>(width),static_cast<float>(tree.height*1.20),
            static_cast<float>(coverage*site.weight*altitudeFade*smoothstep(.03,.34,tree.plant.foliage)),
            static_cast<float>(.89+.19*randomUnit(tree.id+340)),tile,(tree.id&1U)!=0});
    }
    for(std::size_t i=0;i<mesh.terrain.size();i+=3) {
        const auto a=mesh.terrain[i].position,b=mesh.terrain[i+1].position,c=mesh.terrain[i+2].position;
        const double x0=std::min({a.x,b.x,c.x}),x1=std::max({a.x,b.x,c.x}),z0=std::min({a.z,b.z,c.z}),z1=std::max({a.z,b.z,c.z});
        if(x0>11600 || x1< -11600 || z0>11600 || z1< -11600) continue;
        const auto ab=b-a,ac=c-a;const double det=ab.x*ac.z-ab.z*ac.x;if(std::abs(det)<1e-10) continue;
        for(int z=cell(z0);z<=cell(z1);++z) for(int x=cell(x0);x<=cell(x1);++x)
            for(int k=first[z*size+x];k>=0;k=next[static_cast<std::size_t>(k)]) {
                const auto j=static_cast<std::size_t>(k);if(seated[j]) continue;
                auto& root=mesh.treeCards[j].base;
                if(root.x<x0 || root.x>x1 || root.z<z0 || root.z>z1) continue;
                const auto d=root-a;
                const double v=(d.x*ac.z-d.z*ac.x)/det,w=(ab.x*d.z-ab.z*d.x)/det;
                if(v< -1e-8 || w< -1e-8 || v+w>1.00000001) continue;
                root.y=a.y+v*ab.y+w*ac.y;seated[j]=true;
            }
    }
    for(std::size_t i=0;i<seated.size();++i) if(!seated[i]) mesh.treeCards[i].opacity=0;
    std::erase_if(mesh.treeCards,[](const auto& card){return card.opacity<.005f;});
}
}
