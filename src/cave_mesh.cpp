#include "planet/karst.hpp"
#include "planet/terrain_mesh.hpp"

namespace planet {
namespace {
void formation(TerrainMesh& mesh,const CaveSite& site,const Calcite& d,bool hanging,double distance) {
    const double height=hanging ? d.upper : d.lower;
    if(height<=0) return;
    const double width=hanging ? d.upperRadius : d.lowerRadius,sign=hanging ? -1. : 1.;
    const auto id=d.id+(hanging ? 79 : 0);
    const bool distant=distance>42+4*height+12*randomUnit(id+13);
    const int sides=(distant ? 5 : height>2.5 ? 9 : 7)+static_cast<int>(id%3);
    const double start=tau*randomUnit(id+9),warmth=randomUnit(id+10);
    const double root=hanging ? d.ceiling : d.floor;
    const auto direction=site.directionAt(d.x,d.z);
    const auto frame=[&](Vec3 global) {return Vec3{dot(global,mesh.east),dot(global,mesh.anchor),dot(global,mesh.north)};};
    const Vec3 origin=frame(direction*(site.radius+root)-mesh.anchor*site.radius);
    const Vec3 up=frame(direction),dx=frame(site.right),dz=frame(site.forward);
    const auto light=static_cast<float>(std::sqrt(site.skyView(direction)));
    const double lean=.11*width;
    constexpr int rings=5;
    constexpr double levels[rings]{0,.11,.39,.69,.90};
    const std::array<double,rings> radii=hanging ? std::array<double,rings>{1,.79,.48,.25,.10}
                                                  : std::array<double,rings>{1,.84,.59,.36,.19};
    std::array<std::array<Vec3,11>,rings> ring{};
    std::array<Vec3,11> out{};
    for(int j=0;j<sides;++j) {
        const double angle=start+tau*(j+.16*randomUnit(id+17+j))/sides;
        const double x=std::cos(angle),z=std::sin(angle);
        out[j]=dx*x+dz*z;
        const double flute=(.79+.20*randomUnit(id+48+j))*(1+.12*std::cos(3*angle+start));
        for(int i=0;i<rings;++i) {
            const double level=levels[i],r=width*radii[i]*flute;
            double y=sign*height*level;
            if(i==0) {
                // Embed the skirt along the sloped wall, even across a bedding step.
                const auto c=site.columnLocal(d.x+x*r,d.z+z*r);
                const double surface=site.base+site.karst->surface(d.x+x*r,d.z+z*r);
                y=std::min((hanging ? c.ceiling : c.floor)-sign*1.25,surface-.30)-root;
            }
            ring[i][j]=origin+out[j]*r+up*y+dx*(lean*level*std::cos(start))+dz*(lean*level*std::sin(start));
        }
    }
    const auto emit=[&](Vec3 a,Vec3 b,Vec3 c,Vec3 outward,int band) {
        Vec3 normal=normalized(cross(b-a,c-a));
        if(dot(normal,outward)<0) {std::swap(b,c);normal=-normal;}
        const float tone=static_cast<float>(.74+.11*warmth+.035*band);
        const Color mineral{tone,static_cast<float>(tone*(.83+.09*warmth)),static_cast<float>(tone*(.66+.11*warmth))};
        const SurfaceMaterial calcite{{1,0,0,0},.20f,.20f,{}};
        for(const auto p:{a,b,c}) mesh.caves.push_back({p,normal,mineral,p.x*.23+p.y*.14,p.z*.23,calcite,light});
        if(!hanging) mesh.footing.add(a,b,c);
    };
    const Vec3 tip=origin+up*(sign*height)+dx*(lean*std::cos(start))+dz*(lean*std::sin(start));
    for(int j=0;j<sides;++j) {
        const int next=(j+1)%sides;const auto outward=out[j]+out[next];
        const int stride=distant ? 2 : 1;
        for(int i=0;i<rings-1;i+=stride) {
            emit(ring[i][j],ring[i][next],ring[i+stride][next],outward,i);
            emit(ring[i][j],ring[i+stride][next],ring[i+stride][j],outward,i);
        }
        emit(ring.back()[j],ring.back()[next],tip,outward,rings-1);
    }
}
}
void appendCalcite(TerrainMesh& mesh,const CaveSite& site) {
    const auto eye=site.local(mesh.anchor);
    // Closed bends block long sightlines. Keep a streaming margin beyond the
    // headlamp range and skip distant formations when viewing the exposed hill.
    for(const auto& deposit:site.karst->calcite) {
        const double distance=std::hypot(deposit.x-eye.x,deposit.z-eye.z);
        if(distance>150) continue;
        formation(mesh,site,deposit,true,distance);
        formation(mesh,site,deposit,false,distance);
    }
}
} // namespace planet
