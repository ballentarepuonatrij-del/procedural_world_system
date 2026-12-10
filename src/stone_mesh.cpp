#include "planet/stones.hpp"
#include <map>

namespace planet {
namespace {
using Face=std::array<unsigned,3>;
struct Shell {std::vector<Vec3> directions;std::vector<Face> faces;};
const Shell& shell(StoneLod lod) {
    // All resolutions share the same samples. Each midpoint belongs to both
    // adjacent faces, including along the original octahedron's seams.
    static const auto hierarchy=[] {
        std::array<Shell,4> levels;
        levels[0]={{{1,0,0},{0,0,1},{-1,0,0},{0,0,-1},{0,1,0},{0,-1,0}},{}};
        for(unsigned i=0;i<4;++i) {
            levels[0].faces.push_back({4,(i+1)%4,i});
            levels[0].faces.push_back({5,i,(i+1)%4});
        }
        for(unsigned level=1;level<levels.size();++level) {
            auto& out=levels[level];const auto& source=levels[level-1];out.directions=source.directions;
            std::map<std::pair<unsigned,unsigned>,unsigned> edges;
            const auto middle=[&](unsigned a,unsigned b) {
                const auto [it,added]=edges.emplace(std::minmax(a,b),static_cast<unsigned>(out.directions.size()));
                if(added) out.directions.push_back(normalized(source.directions[a]+source.directions[b]));
                return it->second;
            };
            for(const auto& f:source.faces) {
                const unsigned a=middle(f[0],f[1]),b=middle(f[1],f[2]),c=middle(f[2],f[0]);
                out.faces.insert(out.faces.end(),{{f[0],a,c},{a,f[1],b},{c,b,f[2]},{a,b,c}});
            }
        }
        return levels;
    }();
    return hierarchy[1+static_cast<unsigned>(lod)];
}
struct Joint {Vec3 normal;double offset;};
struct Fieldstone {
    const SurfaceObject& stone;
    Vec3 origin,up,right,back,phase,bedNormal;
    Noise noise;
    std::array<Joint,10> joints;
    double blockiness,burial,vertical,depth,lean,crossLean,weather;
    Fieldstone(const SurfaceObject& s,Vec3 base,Vec3 verticalAxis,Vec3 eastAxis)
        : stone(s),origin(base),up(normalized(verticalAxis)),right(rotate(normalized(eastAxis),up,s.angle)),
          back(normalized(cross(right,up))),noise(s.id^0x9c7d52ULL) {
        const auto u=[&](unsigned key){return randomUnit(s.id+key);};
        phase={13*u(410),13*u(411),13*u(412)};
        bedNormal=normalized(Vec3{.63*(u(414)-.5),1,.76*(u(415)-.5)});
        const bool bedded=s.lithology==Rock::Shale || s.lithology==Rock::Sandstone || s.lithology==Rock::Gneiss;
        weather=.18+.67*u(416);
        blockiness=clamp(.24+.54*u(417)+(bedded ? .17 : 0.)-(s.lithology==Rock::Basalt ? .14 : 0.),.13,.91);
        burial=(s.stoneGroup ? .33 : .20)+.19*u(418);
        vertical=s.height/(2*(1-burial));
        depth=.71+.28*u(419);
        lean=.31*(u(420)-.5);crossLean=.29*(u(421)-.5);
        for(unsigned i=0;i<joints.size();++i) {
            const double angle=2.39996323*i+tau*u(422)+.78*(u(430+i)-.5);
            const double y=i<6 ? .82*(u(445+i)-.42) : .59+.74*u(445+i);
            const double breakDepth=i%4==0 ? .59+.22*u(460+i) : .78+.26*u(460+i);
            joints[i]={normalized(Vec3{std::cos(angle),y,std::sin(angle)}),breakDepth};
        }
    }
    Vec3 vector(Vec3 p) const {return right*p.x+up*p.y+back*p.z;}
    struct Sample {Vec3 p,grain;Color rock;float bed,moss;};
    Sample sample(Vec3 d) const {
        const Vec3 sq{d.x*d.x,d.y*d.y,d.z*d.z};
        double reach=mix(1.,1/std::sqrt(std::sqrt(dot(sq,sq))),blockiness);
        for(const auto& cut:joints) {
            const double cosine=dot(d,cut.normal);
            if(cosine*reach>cut.offset) reach=cut.offset/cosine;
        }
        const double coarse=noise.value(d*2.+phase),fine=noise.value(d*5.7+phase);
        reach*=1+.105*coarse+.032*fine;
        Vec3 block=d*reach;
        const double flank=smoothstep(-.25,.78,block.x-.39*block.z);
        const double ledge=smoothstep(-.06,.08,block.y+.38*block.z+.16*coarse-.12);
        block.x*=1-.14*flank*ledge;block.z*=1-.14*flank*ledge;
        const double bedding=dot(block,bedNormal)*9.+.47*coarse+phase.y;
        if(stone.lithology==Rock::Shale || stone.lithology==Rock::Sandstone)
            block=block*(1-.028*std::pow(.5+.5*std::cos(bedding*2.7),4));
        const double y=vertical*(block.y+1.-2*burial);
        Vec3 p{stone.radius*(block.x+lean*block.y),y,stone.radius*(depth*block.z+crossLean*block.y)};
        // A damp poleward shoulder can host cushions below the crown. The
        // underside remains bare even for the wettest stone.
        const double pole=(stone.up.y>=0 ? 1. : -1.)*(d.z*std::cos(stone.angle)-d.x*std::sin(stone.angle));
        const double exposure=.69*d.y+.20*pole+.35*coarse+.14*fine;
        const float moss=stone.moss>0 ? static_cast<float>(clamp((exposure-.88+stone.moss)*1.36,-.35,1.35)) : -.35f;
        const double pad=smoothstep(.22,.74,moss)*std::min(.048,.038*stone.radius)*(.76+.23*fine);
        p+=d*pad;
        auto color=rockBaseColor(stone.lithology);
        const double strata=(stone.lithology==Rock::Gneiss ? .16 : stone.lithology==Rock::Shale || stone.lithology==Rock::Sandstone ? .105 : .038)*std::sin(bedding*1.52);
        const double tone=(.90+.14*weather+.15*coarse+.075*fine+strata)*(.72+.28*smoothstep(-.16,.52,p.y/stone.height));
        color={static_cast<float>(color.r*tone),static_cast<float>(color.g*tone),static_cast<float>(color.b*tone)};
        return {p,p+phase,color,static_cast<float>(dot(p,bedNormal)+phase.x),moss};
    }
};
std::vector<Vec3> shellPositions(const Fieldstone& shape,const Shell& topology,Vec3 supportNormal,
                                 std::vector<Fieldstone::Sample>* appearance=nullptr) {
    std::vector<Vec3> positions;positions.reserve(topology.directions.size());
    const double vertical=std::max(.45,dot(supportNormal,shape.up));
    const double gradeX=clamp(-dot(supportNormal,shape.right)/vertical,-.90,.90);
    const double gradeZ=clamp(-dot(supportNormal,shape.back)/vertical,-.90,.90);
    const double settle=shape.stone.lithology==Rock::Shale ? .72 : .49;
    for(const auto d:topology.directions) {
        const auto sample=shape.sample(d);
        if(appearance) appearance->push_back(sample);
        const auto p=sample.p;const double tilt=settle*(gradeX*p.x+gradeZ*p.z);
        positions.push_back(shape.origin+shape.vector(p)+shape.up*tilt);
    }
    return positions;
}
}
std::vector<Triangle> stoneContactMesh(const SurfaceObject& stone,Vec3 localGroundNormal) {
    const Fieldstone shape(stone,{}, {0,1,0},{1,0,0});
    const auto& topology=shell(StoneLod::Near);
    const auto positions=shellPositions(shape,topology,localGroundNormal);
    std::vector<Triangle> faces;faces.reserve(topology.faces.size());
    for(const auto& f:topology.faces) faces.push_back({positions[f[0]],positions[f[1]],positions[f[2]]});
    return faces;
}
StoneLod stoneLod(double radius,double distance) {
    return distance<5+13*radius ? StoneLod::Near : distance<11+38*radius ? StoneLod::Middle : StoneLod::Far;
}
Color stoneSurfaceColor(const StoneVertex& v) {
    const double m=smoothstep(.24,.62,v.moss);
    const auto channel=[&](float a,double b,double snow){return static_cast<float>(mix(mix(a,b,m),snow,v.snow));};
    return {channel(v.rock.r,.258,.88),channel(v.rock.g,.357,.93),channel(v.rock.b,.121,.97)};
}
void appendStoneMesh(const SurfaceObject& stone,Vec3 base,Vec3 up,Vec3 eastAxis,StoneLod lod,double snow,
                     std::vector<StoneVertex>& vertices,std::vector<Triangle>* shadows,Vec3 supportNormal) {
    const Fieldstone shape(stone,base,up,eastAxis);const auto& topology=shell(lod);
    std::vector<Fieldstone::Sample> samples;samples.reserve(topology.directions.size());
    const auto positions=shellPositions(shape,topology,supportNormal,&samples);
    std::vector<Vec3> normalSums(positions.size());
    std::vector<Vec3> normals;normals.reserve(topology.faces.size());
    for(const auto& f:topology.faces) {
        const auto n=cross(positions[f[1]]-positions[f[0]],positions[f[2]]-positions[f[0]]);
        normals.push_back(normalized(n));
        for(auto i:f) normalSums[i]+=n;
    }
    for(auto& n:normalSums) n=normalized(n);
    const double snowPack=smoothstep(0.,.085,snow);
    for(std::size_t j=0;j<topology.faces.size();++j) for(auto i:topology.faces[j]) {
        const auto& s=samples[i];const auto flat=normals[j],smooth=normalSums[i];
        // Abrupt changes across a fracture retain a planar lip; convex
        // weathered shoulders share most of their lighting across edges.
        const double blend=.82*smoothstep(.67,.985,dot(smooth,flat));
        const auto n=normalized(flat*(1-blend)+smooth*blend);
        const float cover=static_cast<float>(snowPack*smoothstep(.2,.69,dot(n,shape.up)));
        vertices.push_back({positions[i],n,s.rock,s.grain,s.bed,s.moss,cover,stone.lithology});
    }
    if(shadows) {
        // Close concavities can intersect a proxy cap and project triangular
        // spots on sunlit rock. Use the actual near shell; distant casters
        // share a conservative closed silhouette with their visual model.
        const bool near=lod==StoneLod::Near;
        const auto center=base+shape.up*(shape.vertical*(1-2*shape.burial));
        const auto caster=[&](unsigned i){return lod==StoneLod::Middle ? center+(positions[i]-center)*.86 : positions[i];};
        for(const auto& f:(near ? topology : shell(StoneLod::Far)).faces)
            shadows->push_back({caster(f[0]),caster(f[1]),caster(f[2])});
    }
}
} // namespace planet
