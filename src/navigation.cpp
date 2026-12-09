#include "planet/navigation.hpp"
#include "planet/karst.hpp"
#include "planet/hydrology.hpp"
#include <stdexcept>

namespace planet {
Explorer::Explorer(const World& world) { teleport(world,world.findLand()); }
void Explorer::teleport(const World& world, Vec3 position,const Hydrology* water) {
    up_ = normalized(position); heading_ = north(up_); pitch_ = 0;
    altitude_ = (water ? water->ground(world,up_) : world.surface(up_)) + eyeHeight;
    if(water) altitude_+=water->snow.walkingDepth(up_);
    verticalSpeed_ = 0; grounded_ = true; jumpHeld_ = false;
    ropeDistance_=-1; underground_=false; cave_=world.caveSite(up_);
    const auto liquid=liquidAt(world,water,nullptr,up_);
    swimming_=liquid.present && liquid.depth>eyeHeight; underwater_=false; swimVelocity_={};swimDrive_={};
    if(swimming_) { altitude_=liquid.level+0.22; grounded_=false; }
    if(liquid.ice.supports) {altitude_=liquid.surfaceLevel+eyeHeight;swimming_=false;grounded_=true;}
    obstacleAnchor_={};
}
void Explorer::dive(const World& world,Vec3 direction,double depth,const Hydrology* water,const WaterMotion* motion) {
    if(!std::isfinite(depth) || depth<0 || depth>200) throw std::invalid_argument("Dive depth must be in [0,200] m");
    teleport(world,direction,water); const auto liquid=liquidAt(world,water,motion,up_);
    if(liquid.present) altitude_=std::max(liquid.bed+eyeHeight,liquid.level-depth);
    update(world,{},0.001,water,motion);
}
void Explorer::look(double horizontal, double vertical) {
    heading_ = normalized(rotate(heading_,up_,-horizontal));
    pitch_ = clamp(pitch_+vertical,-radians(88),radians(88));
}
bool Explorer::toggleCaveRope(const World& world) {
    if(onCaveRope()) { ropeDistance_=-1;return true; }
    cave_=world.caveSite(up_);
    if(flying || !cave_ || !cave_->karst) return false;
    auto boots=cave_->local(up_);boots.y=altitude_-eyeHeight;
    const auto rope=shaftRope(*cave_);
    const double nearest=rope.nearest(boots);
    if(length(boots-rope.at(nearest))>3.5) return false;
    ropeDistance_=nearest;
    return true;
}
void Explorer::update(const World& world, const Input& input, double dt,const Hydrology* water,const WaterMotion* motion,const Flora* flora,bool wavesMoving) {
    if (!std::isfinite(dt) || dt < 0 || dt > 10) throw std::invalid_argument("Invalid navigation timestep");
    cave_=world.caveSite(up_);
    if(onCaveRope()) {
        if(flying || !cave_ || !cave_->karst) ropeDistance_=-1;
        else {
            const auto rope=shaftRope(*cave_);const double end=rope.length();
            ropeDistance_=clamp(ropeDistance_-clamp(input.vertical,-1.,1.)*(input.sprint ? 4.5 : 2.8)*dt,0.,end);
            const auto boots=rope.at(ropeDistance_);
            up_=cave_->directionAt(boots.x,boots.z);heading_=normalized(heading_-up_*dot(heading_,up_));
            altitude_=boots.y+eyeHeight;verticalSpeed_=0;
            grounded_=false;underground_=false;swimming_=false;underwater_=false;swimDrive_={};swimVelocity_={};
            jumpHeld_=input.jump;
            if((input.vertical>0 && ropeDistance_==0) || (input.vertical<0 && ropeDistance_==end)) {
                ropeDistance_=-1;grounded_=true;
            }
            return;
        }
    }
    unsigned modules=0;
    for(unsigned i=0;i<moduleCount;++i)
        if(world.modules().enabled(static_cast<Module>(i))) modules|=1U<<i;
    if(modules!=obstacleModules_ || world.config().seed!=obstacleSeed_) {
        obstacleAnchor_={}; obstacleModules_=modules; obstacleSeed_=world.config().seed;
    }
    // Physics stays stable after slow frames. The desktop caps elapsed time at 0.1 s.
    while (dt > 1e-10) {
        const double slice = std::min(dt,1.0/120.0);
        step(world,input,slice,water,motion,flora,wavesMoving); dt -= slice;
    }
    jumpHeld_ = input.jump;
}
void Explorer::refreshObstacles(const World& world,const Hydrology* water,const Flora* flora) {
    const double day=flora ? flora->days() : 0;
    const bool young=flora && flora->young();
    if(length(up_-obstacleAnchor_)*world.config().radius<12 && std::abs(day-obstacleFloraDay_)<.25 && young==obstacleYoung_) return;
    obstacles_=surfaceObjects(world,up_,32,false,flora);
    if(water) for(auto& object:obstacles_) object.elevation=water->ground(world,object.up);
    obstacleAnchor_=up_;
    obstacleFloraDay_=day; obstacleYoung_=young;
}
void Explorer::step(const World& world, const Input& input, double dt,const Hydrology* water,const WaterMotion* motion,const Flora* flora,bool wavesMoving) {
    if(!flying) refreshObstacles(world,water,flora);
    auto liquid=liquidAt(world,water,motion,up_);
    const bool onIce=liquid.ice.supports && altitude_-eyeHeight>=liquid.surfaceLevel-.08;
    const double immersed=liquid.present ? clamp((liquid.level-altitude_+eyeHeight)/eyeHeight,0.0,1.0) : 0;
    swimming_=!flying && liquid.depth>1.1 && immersed>0.55;
    const double diveForward=swimming_ && underwater_ ? std::sin(pitch_)*input.forward : 0;
    const double vertical=clamp(input.vertical+diveForward,-1.0,1.0);
    Vec3 tangent = heading_*(input.forward*(swimming_ && underwater_ ? std::cos(pitch_) : 1)) + right()*input.right;
    const double magnitude = length(tangent);
    if (magnitude > 1) tangent = tangent/magnitude;
    const double snowDepth=water && !underground_ ? water->snow.sample(up_).depth : 0;
    const auto groundAt=[&](Vec3 p) {return water ? water->ground(world,p) : world.elevation(p);};
    constexpr double caveFlightLimit=30.0;
    bool inPassage=cave_ && underground_;
    if(flying && cave_ && !underground_) {
        // An open entrance has no roof. The boots cross into it at the local ground level.
        const auto passage=cave_->passage(up_);
        const double boots=altitude_-eyeHeight;
        if(passage.valid() && boots<passage.ceiling && altitude_>passage.floor) {
            const double ground=groundAt(up_);
            inPassage=passage.ceiling>=ground && boots<ground;
        }
    }
    const double speed = flying ? std::min(flightSpeed*(input.sprint ? 8 : 1),inPassage ? caveFlightLimit : 160000.0) :
        (swimming_ ? (input.sprint ? 2.6 : 1.6) : (input.sprint ? 8.0 : 2.5)/std::max(1.0,1+2*(onIce ? 0 : liquid.depth)+2.5*snowDepth));
    Vec3 velocity=tangent*speed;
    swimDrive_=swimming_ ? velocity+up_*(vertical*speed) : Vec3{};
    if(swimming_) {
        if(liquid.ocean && motion) liquid.current=motion->current(up_,std::max(0.0,liquid.level-altitude_))*(1-.85*liquid.ice.cover);
        const auto target=velocity+liquid.current;
        swimVelocity_=swimVelocity_+(target-swimVelocity_)*(1-std::exp(-dt/0.7));
        swimVelocity_=swimVelocity_-up_*dot(swimVelocity_,up_); velocity=swimVelocity_;
    } else swimVelocity_={};
    const Vec3 previous = up_;
    const Vec3 previousHeading = heading_;
    const double angle = length(velocity)*dt/(world.config().radius+altitude_);
    if (angle > 0) {
        const Vec3 axis = normalized(cross(up_,velocity));
        up_ = normalized(rotate(up_,axis,angle));
        heading_ = normalized(rotate(heading_,axis,angle));
        if(flying) cave_=world.caveSite(up_);
    }
    if(!flying && angle>0 && !underground_) {
        for(const auto& object:obstacles_) {
            const double solid=object.collisionRadius();
            if(solid<=0 || altitude_-eyeHeight>object.elevation+object.collisionHeight() ||
               altitude_<object.elevation) continue;
            const double distance=length(up_-object.up)*world.config().radius;
            const double before=length(previous-object.up)*world.config().radius;
            // A player already inside an object (e.g. after toggling detail)
            // can always walk out. Flight deliberately bypasses object collision.
            if(distance<solid+0.3 && distance<before) {
                up_=previous; heading_=previousHeading; break;
            }
        }
    }
    const auto advancedLiquid=angle>0 ? liquidAt(world,water,motion,up_) : liquid;
    const auto liquidFor=[&](Vec3 p)->const LiquidSample& {return length(p-previous)<1e-15 ? liquid : advancedLiquid;};
    struct Space { double floor,ceiling; bool roof,inCavity; };
    const auto column=[&](Vec3 p) {
        const double surface=groundAt(p);
        Space result{surface+(water ? water->snow.walkingDepth(p) : 0),1e8,false,false};
        if(cave_) {
            const auto c=cave_->passage(p);
            if(c.valid() && c.floor<surface) {
                if(c.ceiling>=surface) result={c.floor,1e8,false,true};
                else if(underground_ || ((!flying || inPassage) && altitude_<surface-0.10)) result={c.floor,c.ceiling,true,true};
            }
        }
        return result;
    };
    const auto spaceAt=[&](Vec3 p) {
        auto space=column(p);
        if(!flying && !space.roof) {
            const auto& wet=liquidFor(p);
            if(wet.ice.supports) {
                if(altitude_-eyeHeight>=wet.surfaceLevel-.08) space.floor=std::max(space.floor,wet.surfaceLevel);
                else if(altitude_<=wet.level+.03) space.ceiling=std::min(space.ceiling,wet.level);
                // A body already intersecting a newly formed lid may leave it;
                // phase change must not teleport or trap the observer in a slab.
            }
        }
        if(space.inCavity) for(const auto offset:{east(p)*0.28,-east(p)*0.28,north(p)*0.28,-north(p)*0.28}) {
            const auto other=column(normalized(p+offset/world.config().radius));
            space.floor=std::max(space.floor,other.floor); space.ceiling=std::min(space.ceiling,other.ceiling); space.roof=space.roof || other.roof;
        }
        return space;
    };
    auto space=spaceAt(up_);
    if(angle>0 && (cave_ || inPassage) && (space.ceiling-std::max(space.floor,altitude_-eyeHeight)<eyeHeight+0.20 ||
       (inPassage && space.floor>altitude_-eyeHeight+speed*dt*1.1+0.08))) {
        up_=previous; heading_=previousHeading;
        if(flying) cave_=world.caveSite(previous);
        space=spaceAt(up_);
    }
    double floor=space.floor+eyeHeight;
    // Prevent walking up cliffs; airborne collisions still resolve against the new surface.
    if (!flying && (grounded_ || swimming_) && floor-altitude_ > speed*dt*1.1+0.08) {
        up_ = previous; heading_ = previousHeading;
        space=spaceAt(up_); floor=space.floor+eyeHeight;
    }
    if (flying) {
        double rise=input.vertical*speed*dt;
        if(!inPassage && space.inCavity && rise<0 && speed>caveFlightLimit) {
            // Only the part of this step below the lip uses the passage speed.
            const double aboveLip=std::max(0.,altitude_-eyeHeight-groundAt(up_));
            if(-rise>aboveLip) rise=-aboveLip+(rise+aboveLip)*(caveFlightLimit/speed);
        }
        altitude_ += rise;
        altitude_ = clamp(altitude_,floor,100000.0);
        verticalSpeed_ = 0; grounded_ = altitude_ <= floor+0.01;
    } else if(swimming_) {
        const double buoyancy=world.config().gravity*(1.14*immersed-1);
        const double below=std::max(0.,liquid.level-altitude_+.5*eyeHeight);
        const double orbital=wavesMoving ? liquid.surfaceVerticalSpeed*std::exp(-liquid.orbitalWaveNumber*below) : 0;
        const double relative=verticalSpeed_-orbital;
        verticalSpeed_+=(buoyancy+vertical*5-2.4*relative-.6*std::abs(relative)*relative)*dt;
        altitude_+=verticalSpeed_*dt;
        if(altitude_<floor) { altitude_=floor; verticalSpeed_=std::max(0.0,verticalSpeed_); }
        grounded_=altitude_<=floor+0.01;
    } else {
        if (input.jump && !jumpHeld_ && grounded_) {
            verticalSpeed_ = 4.5; grounded_ = false; jumpHeld_ = true;
        }
        const double g = world.config().gravity*std::pow(world.config().radius/(world.config().radius+altitude_),2);
        if (grounded_ && !input.jump && altitude_-floor < 0.25) altitude_ = floor;
        else {
            verticalSpeed_ -= g*dt;
            altitude_ += verticalSpeed_*dt;
        }
        if (altitude_ <= floor) { altitude_ = floor; verticalSpeed_ = 0; grounded_ = true; }
        else if (altitude_-floor > 0.001) grounded_ = false;
    }
    if(altitude_>space.ceiling-0.20) { altitude_=std::max(floor,space.ceiling-0.20); verticalSpeed_=std::min(0.0,verticalSpeed_); }
    underground_=space.roof && altitude_<world.surface(up_);
    updateImmersion(liquidFor(up_));
}
void Explorer::updateImmersion(const LiquidSample& liquid) {
    if(!liquid.present || altitude_>liquid.level+0.04) underwater_=false;
    else if(altitude_<liquid.level-0.04) underwater_=true;
}
} // namespace planet
