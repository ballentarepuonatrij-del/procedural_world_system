#include "planet/navigation.hpp"
#include "planet/hydrology.hpp"
#include "planet/karst.hpp"

namespace planet {
Vec3 PassiveOpponent::constrain(Vec3 observer,double feet,double radius,Vec3 travel) const {
    if(feet>=elevation+1.86 || feet+Explorer::eyeHeight<=elevation) return travel;
    // Clip only the inward component of a navigation substep. Keep sideways
    // motion, including when leaving flight inside the actor's footprint.
    const auto delta=(observer-up)*(radius+feet);
    const double distance=length(delta);
    constexpr double separation=.60;
    if(distance<1e-8 || distance>=separation+length(travel)) return travel;
    const auto away=normalized(delta-observer*dot(delta,observer));
    const double allowed=std::max(0.,distance-separation);
    return travel+away*std::max(0.,-dot(travel,away)-allowed);
}

bool Explorer::placeOpponent(const World& world,const Hydrology* water,const Flora* flora) {
    if(!handsFree() || !grounded_ || underwater_) return false;
    // Unlike the walking cache, this short query includes the lower layer of
    // vegetation. A juniper can hide the character even though it bends.
    const auto nearby=underground_ ? std::vector<SurfaceObject>{} : surfaceObjects(world,up_,10,true,flora);
    const double feet=altitude_-eyeHeight,scale=world.config().radius+feet;
    const auto directionAt=[&](Vec3 offset){return normalized(up_+offset/scale);};
    const auto floorAt=[&](Vec3 offset)->std::optional<double> {
        const auto p=directionAt(offset);
        const auto wet=liquidAt(world,water,nullptr,p);
        double h=wet.bed;
        if(cave_) {
            const auto space=cave_->passage(p);
            if(underground_) {
                if(!space.valid() || space.ceiling-space.floor<2.1) return {};
                h=space.floor;
            } else {
                // A coastal cave's water bed can lie beneath a solid roof.
                if(cave_->coastal) h=water ? water->ground(world,p) : world.elevation(p);
                if(space.valid() && space.ceiling>=h && space.floor<h) return {};
            }
        }
        if(wet.present && wet.surfaceLevel>h+.06) return {};
        if(!underground_ && water) h+=water->snow.walkingDepth(p);
        return h;
    };
    const auto clear=[&](Vec3 ray,double range,double floor) {
        for(const auto& object:nearby) {
            if(object.kind==DetailKind::Grass && object.height<.8) continue;
            const auto offset=(object.up-up_)*scale;
            const double along=clamp(dot(offset,ray),0.,range);
            const double width=object.kind==DetailKind::Tree ? object.collisionRadius() : object.radius*1.15;
            const double gap=length(offset-ray*along)-width;
            if(gap>.43) continue;
            if(length(offset-ray*range)<width+.43) return false;
            // Avoid hiding the actor behind the trunk or boulder in front of us.
            if(gap<.15 && object.elevation+object.height>mix(feet+eyeHeight,floor+.25,along/range))
                return false;
        }
        return true;
    };
    // Prefer the centre of the view. Probe a bounded fan only on F8. A failed
    // request leaves the previous actor and its contact in place.
    for(double angle:{0.,12.,-12.,24.,-24.,34.,-34.}) {
        const auto ray=rotate(heading_,up_,radians(angle)),side=cross(ray,up_);
        for(double range:{3.,2.35,3.8}) {
            const auto offset=ray*range;
            const auto floor=floorAt(offset);
            if(!floor || std::abs(*floor-feet)>range*.45 || !clear(ray,range,*floor)) continue;
            bool safe=true;
            for(const auto edge:{side*.31,-side*.31,ray*.28,-ray*.28}) {
                const auto h=floorAt(offset+edge);
                if(!h || std::abs(*h-*floor)>.14) {safe=false;break;}
            }
            if(!safe) continue;
            for(double fraction:{.25,.5,.75}) {
                const auto h=floorAt(offset*fraction);
                if(!h || std::abs(*h-mix(feet,*floor,fraction))>.65) {safe=false;break;}
            }
            if(!safe) continue;
            const auto up=directionAt(offset);
            opponent_=PassiveOpponent{up,normalized(up_-up*dot(up_,up)),*floor,underground_};
            return true;
        }
    }
    return false;
}
}
