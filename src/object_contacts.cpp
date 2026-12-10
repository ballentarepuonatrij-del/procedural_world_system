#include "object_contacts.hpp"

namespace planet {
namespace {
constexpr double bodyRadius=.30,walkableY=.64; // about 50 degrees
double horizontalDot(Vec3 a,Vec3 b) {return a.x*b.x+a.z*b.z;}
struct Contact {
    Vec3 normal{};
    double depth=0;
    void consider(Vec3 n,double overlap,Vec3 travel) {
        // Remove only inward motion. This also lets a walker leave an object
        // that appeared around them on load or when a module was enabled.
        const double correction=std::min(overlap,-dot(n,travel));
        if(correction>depth) {normal=n;depth=correction;}
    }
};
using Polygon=std::array<Vec3,6>;
unsigned clipHeight(const Polygon& input,unsigned count,Polygon& output,double y,bool above) {
    unsigned used=0;
    for(unsigned i=0;i<count;++i) {
        const auto a=input[(i+count-1)%count],b=input[i];
        const bool insideA=above ? a.y>=y : a.y<=y,insideB=above ? b.y>=y : b.y<=y;
        if(insideA!=insideB) output[used++]=a+(b-a)*((y-a.y)/(b.y-a.y));
        if(insideB) output[used++]=b;
    }
    return used;
}
// Distance to the footprint of the part of a facet alongside the body.
// Clipping at the raised foot lets a shin clear a low lip and a jumping
// walker clear the same edge as soon as the soles have passed it.
void wallContact(const Triangle& t,Vec3 normal,Vec3 p,Vec3 travel,double low,double high,Contact& contact) {
    Vec3 outward{normal.x,0,normal.z};
    if(horizontalDot(outward,travel)>=-1e-10) return;
    Polygon a{t.a,t.b,t.c},b;
    const auto above=clipHeight(a,3,b,low,true);
    if(!above) return;
    const auto count=clipHeight(b,above,a,high,false);
    if(!count) return;
    double best=1e30,left=0,right=0,area=0;Vec3 nearest{};
    for(unsigned i=0;i<count;++i) {
        const auto start=a[i],edge=a[(i+1)%count]-start,offset=p-start;
        area+=start.x*edge.z-start.z*edge.x;
        const double side=edge.x*offset.z-edge.z*offset.x;
        left=std::max(left,side);right=std::min(right,side);
        const double along=clamp(horizontalDot(offset,edge)/std::max(1e-18,horizontalDot(edge,edge)),0.,1.);
        const auto delta=offset-edge*along;
        const double square=horizontalDot(delta,delta);
        if(square<best) {best=square;nearest={delta.x,0,delta.z};}
    }
    // A vertical facet projects to a segment. Only a polygon with area
    // can contain the query point.
    if(std::abs(area)>1e-12 && (left<1e-10 || right> -1e-10)) best=0;
    if(best>=bodyRadius*bodyRadius) return;
    const double distance=std::sqrt(best);
    if(distance>1e-7) {
        if(horizontalDot(nearest,outward)<=0) return;
        outward=nearest/distance;
    } else outward=normalized(outward);
    contact.consider(outward,bodyRadius-distance,travel);
}
}
int ObjectContacts::Stone::cell(double value) const {
    return clamp(static_cast<int>((value/extent+1)*(.5*grid)),0,grid-1);
}
Vec3 ObjectContacts::Stone::local(Vec3 direction) const {
    const auto delta=(direction-up)*scale;
    return {dot(delta,east),0,dot(delta,south)};
}
const ObjectContacts::Face* ObjectContacts::Stone::top(Vec3 p,double& height) const {
    if(std::abs(p.x)>extent || std::abs(p.z)>extent) return nullptr;
    const Face* highest=nullptr;
    for(auto i:columns[cell(p.z)*grid+cell(p.x)]) {
        const auto& f=faces[i];
        const auto& t=f.triangle;const auto b=t.b-t.a,c=t.c-t.a,d=p-t.a;
        const double det=b.x*c.z-b.z*c.x;
        const double u=(d.x*c.z-d.z*c.x)/det,v=(b.x*d.z-b.z*d.x)/det;
        if(u< -1e-8 || v< -1e-8 || u+v>1.00000001) continue;
        const double y=t.a.y+u*b.y+v*c.y;
        if(!highest || y>height) {height=y;highest=&f;}
    }
    return highest;
}
ObjectContacts::ObjectContacts(const World& world,const Hydrology* water,std::span<const SurfaceObject> objects,Vec3 observer)
    : radius_(world.config().radius) {
    for(const auto& object:objects) {
        // The small flexible shoots in a young stand yield below the knee.
        if(object.kind==DetailKind::Tree && object.height>stepHeight && object.collisionRadius()>0) {
            trunks_.push_back({object.up,object.elevation,object.collisionHeight(),object.collisionRadius()});
        }
        // The neighbourhood recentres after 12 m. Keep every shell the walker
        // or a boot could reach before that, including overlapping satellites.
        if(object.kind!=DetailKind::Rock || length(object.up-observer)*radius_>14+2*object.radius) continue;
        const auto foundation=stoneFoundation(world,water,object);
        auto& s=stones_.emplace_back();
        s.up=object.up;s.east=east(s.up);s.south=-north(s.up);
        s.base=foundation.elevation;s.scale=radius_+s.base;
        const auto n=foundation.normal;
        const auto mesh=stoneContactMesh(object,{dot(n,s.east),dot(n,s.up),dot(n,s.south)});
        s.faces.reserve(mesh.size());
        for(const auto& t:mesh) {
            const Vec3 lo{std::min({t.a.x,t.b.x,t.c.x}),std::min({t.a.y,t.b.y,t.c.y}),std::min({t.a.z,t.b.z,t.c.z})};
            const Vec3 hi{std::max({t.a.x,t.b.x,t.c.x}),std::max({t.a.y,t.b.y,t.c.y}),std::max({t.a.z,t.b.z,t.c.z})};
            s.faces.push_back({t,normalized(cross(t.b-t.a,t.c-t.a)),lo,hi});
            s.extent=std::max({s.extent,-lo.x,-lo.z,hi.x,hi.z});
        }
        for(std::size_t i=0;i<s.faces.size();++i) {
            const auto& face=s.faces[i];if(face.normal.y<=1e-6) continue;
            for(int z=s.cell(face.low.z);z<=s.cell(face.high.z);++z)
                for(int x=s.cell(face.low.x);x<=s.cell(face.high.x);++x)
                    s.columns[z*s.grid+x].push_back(static_cast<unsigned short>(i));
        }
    }
}
std::optional<double> ObjectContacts::support(Vec3 up,double ceiling) const {
    std::optional<double> result;
    for(const auto& s:stones_) {
        if(length(up-s.up)*s.scale>s.extent*1.42) continue;
        double y=0;if(!s.top(s.local(up),y)) continue;
        y+=s.base;
        if(y<=ceiling && (!result || y>*result)) result=y;
    }
    return result;
}
Vec3 ObjectContacts::constrain(Vec3 up,Vec3 travel,double feet,double bodyHeight,bool stepping) const {
    const double radial=radius_+feet;
    const double clearance=stepping ? stepHeight : .008;
    for(int pass=0;pass<4;++pass) {
        Contact contact;
        const auto target=normalized(up+travel/radial);
        for(const auto& t:trunks_) {
            if(feet>=t.base+t.height || feet+bodyHeight<t.base) continue;
            const auto delta=(target-t.up)*radial;const double d=length(delta);
            if(d<t.radius+bodyRadius && d>1e-9) {
                const auto n=normalized(delta-up*dot(delta,up));
                contact.consider(n,t.radius+bodyRadius-d,travel);
            }
        }
        for(const auto& s:stones_) {
            if(length(target-s.up)*s.scale>s.extent*1.42+bodyRadius) continue;
            const auto p=s.local(target),before=s.local(up);
            const Vec3 move=p-before;
            const double low=feet+clearance-s.base,high=feet+bodyHeight-s.base;
            Contact local;
            for(const auto& face:s.faces) {
                if(face.normal.y>=walkableY || face.high.y<low || face.low.y>high ||
                   face.high.x<p.x-bodyRadius || face.low.x>p.x+bodyRadius ||
                   face.high.z<p.z-bodyRadius || face.low.z>p.z+bodyRadius) continue;
                wallContact(face.triangle,face.normal,p,move,low,high,local);
            }
            double y=0;
            if(const auto* face=s.top(p,y);face && y+s.base>feet+.001) {
                // A long steep flank cannot become an unlimited succession of
                // small steps. A reachable low crown can still be stepped onto.
                if(y>low || (face->normal.y<walkableY && y>stepHeight)) {
                    double prior=0;
                    if(!s.top(before,prior) || y>prior+1e-5) {
                        auto downhill=Vec3{face->normal.x,0,face->normal.z};
                        if(length(downhill)<1e-6 || dot(downhill,move)>=0) downhill=-move;
                        local.consider(normalized(downhill),length(move),move);
                    }
                }
            }
            if(local.depth>contact.depth)
                contact={s.east*local.normal.x+s.south*local.normal.z,local.depth};
        }
        if(contact.depth<1e-7) break;
        travel+=contact.normal*contact.depth;
        travel=travel-up*dot(travel,up);
    }
    return travel;
}
} // namespace planet
