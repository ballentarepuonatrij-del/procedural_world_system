#include "planet/surface_pick.hpp"

namespace planet {
namespace {
Vec3 minimum(Vec3 a,Vec3 b) {return {std::min(a.x,b.x),std::min(a.y,b.y),std::min(a.z,b.z)};}
Vec3 maximum(Vec3 a,Vec3 b) {return {std::max(a.x,b.x),std::max(a.y,b.y),std::max(a.z,b.z)};}
}
const char* surfaceName(SurfaceKind kind) {
    switch(kind) {
        case SurfaceKind::Terrain: return "GROUND";
        case SurfaceKind::Snow: return "SNOW";
        case SurfaceKind::Cave: return "CAVE";
        case SurfaceKind::Stone: return "ROCK";
        case SurfaceKind::Wood: return "WOOD";
        case SurfaceKind::Animal: return "ANIMAL";
        case SurfaceKind::Opponent: return "OPPONENT";
        case SurfaceKind::Water: return "WATER";
        case SurfaceKind::Ice: return "ICE";
    }
    return "NONE";
}
SurfaceHit SurfaceHit::transformed(Vec3 origin,Vec3 x,Vec3 y,Vec3 z) const {
    const auto rotate=[&](Vec3 p){return x*p.x+y*p.y+z*p.z;};
    return {kind,id,distance,origin+rotate(point),rotate(normal)};
}
SurfaceRay::SurfaceRay(Vec3 eye,Vec3 forward,double nearPlane) : eye_(eye),near_(std::max(0.,nearPlane)) {
    if(length(forward)>1e-12 && near_<range) {
        direction_=normalized(forward);
        shorten(range);
    }
}
void SurfaceRay::shorten(double distance) {
    far_=distance;
    const auto end=eye_+direction_*far_;
    low_=minimum(eye_,end);high_=maximum(eye_,end);
}
bool SurfaceRay::intersects(Vec3 low,Vec3 high) const {
    if(!far_ || low.x>high_.x || low.z>high_.z || low.y>high_.y ||
       high.x<low_.x || high.z<low_.z || high.y<low_.y) return false;
    double from=near_,to=far_;
    const auto slab=[&](double origin,double dir,double a,double b) {
        if(std::abs(dir)<1e-15) return origin>=a && origin<=b;
        double enter=(a-origin)/dir,leave=(b-origin)/dir;
        if(enter>leave) std::swap(enter,leave);
        from=std::max(enter,from);to=std::min(leave,to);
        return from<=to;
    };
    return slab(eye_.x,direction_.x,low.x,high.x) && slab(eye_.z,direction_.z,low.z,high.z)
        && slab(eye_.y,direction_.y,low.y,high.y);
}
void SurfaceRay::consider(Vec3 a,Vec3 b,Vec3 c,SurfaceKind kind,std::uint64_t id,Vec3 iceCover) {
    // Cheap rejection also covers streamed water and animated triangles.
    if(!far_ || std::min({a.x,b.x,c.x})>high_.x || std::max({a.x,b.x,c.x})<low_.x ||
       std::min({a.z,b.z,c.z})>high_.z || std::max({a.z,b.z,c.z})<low_.z ||
       std::min({a.y,b.y,c.y})>high_.y || std::max({a.y,b.y,c.y})<low_.y) return;
    const auto ab=b-a,ac=c-a,p=cross(direction_,ac);
    const double det=dot(ab,p);
    if(std::abs(det)<1e-13) return;
    const auto offset=eye_-a;
    const double u=dot(offset,p)/det;
    constexpr double eps=1e-10;
    if(u< -eps || u>1+eps) return;
    const auto q=cross(offset,ab);
    const double v=dot(direction_,q)/det;
    if(v< -eps || u+v>1+eps) return;
    const double t=dot(ac,q)/det;
    if(!(t>=near_ && t<=far_) || (hit_ && t==far_)) return;
    if(kind==SurfaceKind::Water && dot({1-u-v,u,v},iceCover)>=.5) kind=SurfaceKind::Ice;
    const auto n=normalized(cross(ab,ac));
    hit_=SurfaceHit{kind,id,t,eye_+direction_*t,det>0 ? n : -n};
    shorten(t);
}
void SurfaceRay::opponent(std::span<const Triangle> faces,Vec3 origin,Vec3 x,Vec3 y,Vec3 z) {
    if(!far_ || faces.empty()) return;
    // Invert the rigid draw transform once. Only the animated body triangles
    // decide the result, including empty space between the limbs.
    const auto local=[&](Vec3 p){return Vec3{dot(p,x),dot(p,y),dot(p,z)};};
    SurfaceRay actor(local(eye_-origin),local(direction_),near_);
    actor.shorten(far_);
    if(!actor.intersects({-.65,-.5,-.65},{.65,2.2,.65})) return;
    for(const auto& t:faces) actor.consider(t.a,t.b,t.c,SurfaceKind::Opponent,1);
    if(actor.hit_ && (!hit_ || actor.far_<far_)) {
        hit_=actor.hit_->transformed(origin,x,y,z);
        shorten(actor.far_);
    }
}
void PickMesh::add(Vec3 a,Vec3 b,Vec3 c,SurfaceKind kind,std::uint64_t id,int slot,Vec3 weights) {
    const auto lo=minimum(minimum(a,b),c),hi=maximum(maximum(a,b),c);
    // Leave room for travel while the next local mesh is in flight.
    constexpr double extent=SurfaceRay::range+48;
    if(lo.x>extent || lo.z>extent || hi.x< -extent || hi.z< -extent) return;
    if(batches_.empty() || batches_.back().count>=32 || batches_.back().id!=id ||
       batches_.back().kind!=kind || batches_.back().slot!=slot)
        batches_.push_back({lo,hi,faces_.size(),0,kind,id,slot,0});
    auto& batch=batches_.back();
    batch.low=minimum(batch.low,lo);batch.high=maximum(batch.high,hi);++batch.count;
    batch.weight=std::max({batch.weight,weights.x,weights.y,weights.z});
    faces_.push_back({a,b,c,{static_cast<float>(weights.x),static_cast<float>(weights.y),static_cast<float>(weights.z)}});
}
void PickMesh::query(SurfaceRay& ray,std::span<const Vec3> bends) const {
    for(const auto& batch:batches_) {
        Vec3 motion{};
        if(batch.slot>=0 && static_cast<std::size_t>(batch.slot)<bends.size()) {
            const auto bend=bends[static_cast<std::size_t>(batch.slot)];
            motion=bend-Vec3{0,.5*dot(bend,bend),0};
        }
        const auto limit=motion*batch.weight;
        if(!ray.intersects(batch.low+minimum({},limit),batch.high+maximum({},limit))) continue;
        for(std::size_t i=batch.first;i<batch.first+batch.count;++i) {
            const auto& f=faces_[i];
            ray.consider(f.a+motion*f.weights[0],f.b+motion*f.weights[1],f.c+motion*f.weights[2],batch.kind,batch.id);
        }
    }
}
} // namespace planet
