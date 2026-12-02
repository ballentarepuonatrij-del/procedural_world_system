#include "planet/water_view.hpp"
#include <queue>
#include <stdexcept>

namespace planet {
ViewFrustum::ViewFrustum(Vec3 eye,Vec3 forward,Vec3 up,double fov,double aspect,double nearPlane,double farPlane)
    : eye_(eye),forward_(normalized(forward)),right_(normalized(cross(forward_,up))),up_(cross(right_,forward_)),
      tanX_(std::tan(fov/2)*aspect),tanY_(std::tan(fov/2)),marginX_(std::hypot(1.,tanX_)),marginY_(std::hypot(1.,tanY_)),near_(nearPlane),far_(farPlane),eyeTolerance_(length(eye)*1e-6) {
    if(!std::isfinite(length(eye)) || !std::isfinite(length(forward)) || !std::isfinite(length(up)) ||
       length(forward)<1e-8 || length(cross(forward,up))<1e-8 || !std::isfinite(fov) || fov<=0 || fov>=pi ||
       !std::isfinite(aspect) || aspect<=0 || !std::isfinite(near_) || near_<=0 || !std::isfinite(far_) || far_<=near_)
        throw std::invalid_argument("Invalid view frustum");
}
unsigned char ViewFrustum::outside(Vec3 position,double displacement) const {
    const auto delta=position-eye_;const double x=dot(delta,right_),y=dot(delta,up_),z=dot(delta,forward_);
    // OpenGL may transform the submitted doubles in single precision. Keep a
    // small relative margin so CPU culling cannot shave off boundary pixels.
    displacement+=eyeTolerance_+(std::abs(x)+std::abs(y)+std::abs(z))*1e-6;
    const double mx=displacement*marginX_+1e-7,my=displacement*marginY_+1e-7;
    return static_cast<unsigned char>((x < -z*tanX_-mx ? 1 : 0)|(x > z*tanX_+mx ? 2 : 0)|
        (y < -z*tanY_-my ? 4 : 0)|(y > z*tanY_+my ? 8 : 0)|
        (z < near_-displacement-1e-7 ? 16 : 0)|(z > far_+displacement+1e-7 ? 32 : 0));
}
std::size_t clipSwashTrail(const std::array<SwashTrailPoint,3>& triangle,std::array<SwashTrailPoint,5>& result) {
    std::copy(triangle.begin(),triangle.end(),result.begin());
    std::size_t count=3;
    for(bool previous:{true,false}) {
        std::array<SwashTrailPoint,5> next{};
        std::size_t n=0;
        for(std::size_t i=0;i<count;++i) {
            const auto& a=result[i];const auto& b=result[(i+1)%count];
            const double da=previous ? a.previousDepth : -a.currentDepth;
            const double db=previous ? b.previousDepth : -b.currentDepth;
            if(da>=0) next[n++]=a;
            if((da<0 && db>0) || (da>0 && db<0)) {
                const double t=da/(da-db);
                next[n++]={a.bed+(b.bed-a.bed)*t,mix(a.currentDepth,b.currentDepth,t),mix(a.previousDepth,b.previousDepth,t)};
            }
        }
        result=next;count=n;
    }
    return count;
}
bool WaterSurfaceCache::update(const World& world,const Hydrology& water,std::span<const SurfaceWaterVertex> vertices,
    std::span<const std::array<std::size_t,3>> triangles,Vec3 anchor,Vec3 east,Vec3 north) {
    const auto& c=world.config();const bool ocean=world.modules().enabled(Module::Ocean);
    if(valid_ && revision_==water.revision() && steps_==water.steps() && seed_==c.seed && radius_==c.radius && sea_==c.seaLevel &&
       ocean_==ocean && points_.size()==vertices.size() && triangles_==triangles.size() && length(anchor_-anchor)==0) return false;
    valid_=false;points_.assign(vertices.size(),{});wetVertices_.clear();wetTriangles_.clear();
    const auto origin=anchor*c.radius;
    for(std::size_t i=0;i<vertices.size();++i) {
        const auto& v=vertices[i];if(!v.available) continue;
        auto& p=points_[i];p.ground=water.sample(v.up);const auto& g=p.ground;
        p.ocean=!v.river && !v.inland && ocean && (v.altitude<c.seaLevel || !g.available || g.depth+g.frozenDepth<.0005);
        p.depth=v.river ? -.01 : v.inland ? v.level-v.altitude : p.ocean ? c.seaLevel-v.altitude : (g.available ? (g.depth+g.frozenDepth)*g.weight : 0);
        const double level=p.ocean ? c.seaLevel : v.altitude+p.depth;
        p.ice=water.iceAt(v.up,p.depth,level,p.ocean);
        const auto position=v.up*(c.radius+level+p.ice.freeboard)-origin;
        p.base={dot(position,east),dot(position,anchor),dot(position,north)};
    }
    using Visit=std::pair<double,std::size_t>;
    std::priority_queue<Visit,std::vector<Visit>,std::greater<>> front;
    const auto visit=[&](std::size_t index,double distance,double open,double sill) {
        auto& p=points_[index];
        if(open>.001 && distance<p.shoreDistance && (p.ocean || distance<18)) {
            p.shoreDistance=distance;p.shoreOpen=open;p.shoreSill=std::max(sill,-p.depth);front.emplace(distance,index);
        }
    };
    const auto sameBank=[&](std::size_t a,std::size_t b) {
        const auto& va=vertices[a];const auto& vb=vertices[b];
        return va.available && vb.available && !va.river && !vb.river && va.spacing<28 && vb.spacing<28 &&
            ((points_[a].ocean && points_[b].ocean) || (va.inland && vb.inland && std::abs(va.level-vb.level)<.01));
    };
    for(const auto& t:triangles) {
        if(t[0]>=vertices.size() || t[1]>=vertices.size() || t[2]>=vertices.size()) throw std::invalid_argument("Invalid water triangle");
        const bool wet=points_[t[0]].depth>0;
        if((points_[t[1]].depth>0)==wet && (points_[t[2]].depth>0)==wet) continue;
        for(unsigned j=0;j<3;++j) {
            const auto a=t[j],b=t[(j+1)%3];const double da=points_[a].depth,db=points_[b].depth;
            if((da>0)==(db>0) || !sameBank(a,b)) continue;
            const double open=points_[da>0 ? a : b].ice.waveFactor();
            const double metres=length(vertices[a].up-vertices[b].up)*c.radius;
            const double fraction=da/(da-db);
            visit(a,metres*fraction,open,0);visit(b,metres*(1-fraction),open,0);
        }
    }
    if(!front.empty()) {
        // Extend across connected shallow bed triangles only. Distance and the
        // highest possible run-up both limit how far water can cross dry land.
        struct Link {std::size_t vertex;int next;double metres;};
        std::vector<Link> links;
        std::vector<int> head(vertices.size(),-1);
        const auto passable=[&](std::size_t i) {
            const auto& p=points_[i];
            return p.depth>=-ShoreWaves::maxRise(p.ocean) && p.depth<(p.ocean ? 8. : 3.3) && (p.depth<=0 || p.ice.waveFactor()>.001);
        };
        for(const auto& t:triangles) for(unsigned j=0;j<3;++j) {
            const auto a=t[j],b=t[(j+1)%3];
            if(!passable(a) || !passable(b) || !sameBank(a,b) || (points_[a].depth>0)!=(points_[b].depth>0)) continue;
            const double metres=length(vertices[a].up-vertices[b].up)*c.radius;
            if(metres>=ShoreWaves::reach) continue;
            links.push_back({b,head[a],metres});head[a]=static_cast<int>(links.size()-1);
            links.push_back({a,head[b],metres});head[b]=static_cast<int>(links.size()-1);
        }
        while(!front.empty()) {
            const auto [distance,a]=front.top();front.pop();
            if(distance!=points_[a].shoreDistance) continue;
            for(int i=head[a];i>=0;i=links[static_cast<std::size_t>(i)].next) {
                const auto& edge=links[static_cast<std::size_t>(i)];
                const auto& next=points_[edge.vertex];
                visit(edge.vertex,distance+edge.metres,std::min(points_[a].shoreOpen,next.ice.waveFactor()),points_[a].shoreSill);
            }
        }
    }
    std::vector<unsigned char> used(vertices.size(),0);
    for(std::size_t i=0;i<triangles.size();++i) {
        const auto& t=triangles[i];
        const auto possible=[&](std::size_t v) {
            const auto& p=points_[v];
            return p.depth>.0005 || (p.shoreOpen>0 && p.depth>-ShoreWaves::maxRise(p.ocean));
        };
        if(!possible(t[0]) && !possible(t[1]) && !possible(t[2])) continue;
        wetTriangles_.push_back(i);
        for(const auto j:t) if(!used[j]) {used[j]=1;wetVertices_.push_back(j);}
    }
    revision_=water.revision();steps_=water.steps();seed_=c.seed;radius_=c.radius;sea_=c.seaLevel;
    ocean_=ocean;anchor_=anchor;triangles_=triangles.size();valid_=true;++rebuilds_;return true;
}
} // namespace planet
