#include "planet/explorer_body.hpp"
#include "planet/navigation.hpp"

namespace planet {
namespace {
Vec3 tangent(Vec3 v,Vec3 up) {return v-up*dot(v,up);}
Vec3 towards(Vec3 from,Vec3 to,double distance) {
    const auto delta=to-from;const double d=length(delta);
    return d>distance ? from+delta*(distance/d) : to;
}
Vec3 turn(Vec3 from,Vec3 to,Vec3 up,double amount) {
    const double a=std::atan2(dot(cross(from,to),up),dot(from,to));
    return normalized(rotate(from,up,clamp(a,-amount,amount)));
}
BootPose fitBoot(Vec3 point,Vec3 heading,Vec3 up,double lift,double roll,const BodySurface& surface) {
    const auto lateral=normalized(cross(heading,up));
    const double along=dot(surface(point+heading*.17).support-surface(point-heading*.08).support,up)/.25;
    const double across=dot(surface(point+lateral*.057).support-surface(point-lateral*.057).support,up)/.114;
    auto n=normalized(up-heading*clamp(along,-2.,2.)-lateral*clamp(across,-2.,2.));
    const auto right=normalized(cross(heading,n)),flatForward=cross(n,right);
    const auto forward=rotate(flatForward,right,roll);
    n=rotate(n,right,roll);
    const double pivot=roll>0 ? -.096 : .199;
    point+=(flatForward-forward)*pivot;
    // A rigid sole can bridge a triangle seam. Raise the entire sole by the
    // largest residual at its perimeter, keeping at least one point in contact.
    const auto contact=surface(point);
    double height=dot(contact.support-point,up);
    for(const auto& xy:bootOutline) {
        const auto rim=point+right*xy[0]+forward*xy[1];
        height=std::max(height,dot(surface(rim).support-rim,up));
    }
    // Lift out of the compressed layer as weight transfers to the other foot.
    const double unpack=contact.snowSink*smoothstep(0.,.085,lift);
    return {point+up*(height+lift+unpack),right,n,forward,false};
}
Vec3 joint(Vec3 root,Vec3 end,Vec3 bend,double upper,double lower) {
    const auto delta=end-root;const double d=clamp(length(delta),std::abs(upper-lower)+1e-5,upper+lower-1e-5);
    const auto axis=normalized(delta);
    const double along=(upper*upper-lower*lower+d*d)/(2*d);
    return root+axis*along+normalized(tangent(bend,axis))*std::sqrt(std::max(0.,upper*upper-along*along));
}
}
void ExplorerGait::reset() {*this=ExplorerGait{};}
ExplorerPose ExplorerGait::update(const BodyFrame& frame,double seconds,const BodySurface& surface) {
    if(frame.flying) {reset();return {};}
    const auto up=normalized(frame.up),look=normalized(tangent(frame.forward,up));
    const auto base=frame.eye-up*Explorer::eyeHeight;
    const bool grounded=frame.grounded && !frame.swimming;
    const auto socket=[&](Vec3 center,Vec3 heading,int i) {
        return center+heading*(i ? -.022 : .008)+normalized(cross(heading,up))*(i ? .130 : -.130);
    };
    const auto plantBoth=[&] {
        for(int i=0;i<2;++i) {
            auto& f=feet_[i];f={};f.point=socket(base,forward_,i);f.forward=forward_;
        }
        phase_=activity_=speed_=0;moving_=false;
    };
    if(!initialized_ || length(base-lastBase_)>3.) {
        initialized_=true;lastBase_=base;forward_=look;plantBoth();supported_=grounded;
        handHeading_=look;handPitch_=frame.lookPitch;verticalLag_=0;
        liftSpeed_=handTime_=0;
        // Restore a held pose after rebuilding the view (e.g. leaving the globe).
        swordSpeed_=0;
        swordPhase_=frame.hands==HandMode::Sword && !frame.swimming ? 1. : 0.;
        handLift_=swordPhase_;
        inWater_=frame.swimming ? 1. : 0.;crawl_=swimPitch_=swimPhase_=0;
    }
    if(grounded!=supported_) {plantBoth();supported_=grounded;lastBase_=base;}
    const double dt=clamp(seconds,0.,.15);
    const auto delta=tangent(base-lastBase_,up);
    const double verticalSpeed=dt>1e-8 ? clamp(dot(base-lastBase_,up)/dt,-5.,5.) : 0.;
    // A critically damped reach can reverse at any point without restarting
    // the gesture. Use real frame time even when the planet clock is sped up.
    const bool drawing=frame.hands==HandMode::Sword && !frame.swimming;
    // A single reversible timeline keeps blade and case aligned even when
    // switching selections halfway through a gesture.
    const double speedGoal=drawing ? .71 : frame.swimming ? -2.5 : -.76;
    const double acceleration=1-std::exp(-24*dt);
    swordPhase_=clamp(swordPhase_+speedGoal*dt+(swordSpeed_-speedGoal)*acceleration/24,0.,1.);
    swordSpeed_+=(speedGoal-swordSpeed_)*acceleration;
    if(swordPhase_==0 || swordPhase_==1) swordSpeed_=0;
    // Reach from the current stance, and finish returning the sword before
    // lowering the arms. The selection can change while the hands are busy.
    const bool open=frame.hands==HandMode::Empty || (drawing && handLift_>=.5);
    const double targetLift=!frame.swimming && (open || swordPhase_>=.32) ? 1. : 0.;
    const double liftError=handLift_-targetLift;
    constexpr double rate=10.5;
    const double drag=liftSpeed_+rate*liftError,decay=std::exp(-rate*dt);
    handLift_=targetLift+(liftError+drag*dt)*decay;
    liftSpeed_=(liftSpeed_-rate*drag*dt)*decay;
    if(std::abs(handLift_-targetLift)<.0001 && std::abs(liftSpeed_)<.001) {
        handLift_=targetLift;liftSpeed_=0;
    }
    handTime_+=dt;
    verticalLag_+=(-.006*verticalSpeed-verticalLag_)*(1-std::exp(-11*dt));
    const double pitchChange=(frame.lookPitch-handPitch_)*(1-std::exp(-16*dt));
    handPitch_+=swordPhase_>SwordPose::clearCase ? clamp(pitchChange,-6*dt,6*dt) : pitchChange;
    handHeading_=normalized(tangent(handHeading_,up));
    const double yawError=std::acos(clamp(dot(handHeading_,look),-1.,1.));
    handHeading_=turn(handHeading_,look,up,std::min(8*dt,yawError*(1-std::exp(-15*dt))));
    const double distance=length(delta),speed=dt>1e-8 ? distance/dt : 0.;
    const bool walking=grounded && speed>.025;
    const auto direction=distance>1e-9 ? delta/distance : look;
    const double drive=frame.swimming ? length(frame.swimDrive) : 0.;
    const auto driveAcross=tangent(frame.swimDrive,up);
    const auto bodyHeading=drive>.12 && length(driveAcross)>.08 ? normalized(driveAcross) : look;
    const double stroke=smoothstep(.12,1.55,drive)*smoothstep(1.1,1.8,frame.waterDepth);
    const double pitch=drive>.12 ? std::asin(clamp(dot(frame.swimDrive,up)/drive,-1.,1.)) : 0.;
    // Split long rendered frames along the actual path. Contacts stay in
    // planet coordinates when the terrain worker changes its local origin.
    const int count=std::max(1,static_cast<int>(std::ceil(dt*120)));
    const double h=dt/count;
    for(int slice=1;slice<=count;++slice) {
        const auto center=lastBase_+(base-lastBase_)*(static_cast<double>(slice)/count);
        forward_=normalized(tangent(forward_,up));
        const double yaw=std::acos(clamp(dot(forward_,bodyHeading),-1.,1.));
        const double allowance=frame.swimming ? 0. : walking ? radians(4) : mix(radians(28),radians(5),handLift_);
        forward_=turn(forward_,bodyHeading,up,std::min(6.4*h,std::max(0.,yaw-allowance)));
        speed_+=(speed-speed_)*(1-std::exp(-12*h));
        activity_+=((walking ? 1. : 0.)-activity_)*(1-std::exp(-9*h));
        if(frame.swimming || inWater_>0) {
            inWater_+=((frame.swimming ? 1. : 0.)-inWater_)*(1-std::exp(-7*h));
            crawl_+=(stroke-crawl_)*(1-std::exp(-3.5*h));
            swimPitch_+=(clamp(pitch,-radians(58),radians(63))-swimPitch_)*(1-std::exp(-4*h));
            swimPhase_+=h*mix(.62,.69+.20*smoothstep(1.5,2.6,drive),crawl_);
            swimPhase_-=std::floor(swimPhase_);
            if(!frame.swimming && inWater_<.001) inWater_=crawl_=swimPitch_=0;
        }
        if(!grounded) continue;
        if(walking) {
            // One cycle spans two steps. Longer sprint strides add
            // distance in the airborne interval as stance time shortens.
            const double fullStride=2*(.50+.33*smoothstep(0,2.5,speed_)+.90*smoothstep(2.5,8.,speed_));
            const double stride=fullStride*mix(.38,1.,smoothstep(.32,.98,activity_));
            const double duty=mix(.57,.30,smoothstep(2.3,7.4,speed_));
            const bool redirected=moving_ && dot(direction,lastDirection_)<.72;
            if(redirected) {
                activity_=.18;
                // Start the new swing at the current footprint when reversing
                // or changing from forward travel to a side step.
                for(auto& f:feet_) f.planted=true;
            }
            if(!moving_ || redirected) {
                const double left=dot(feet_[0].point-socket(center,forward_,0),direction);
                const double right=dot(feet_[1].point-socket(center,forward_,1),direction);
                phase_=left<=right ? duty : duty-.5;
            }
            lastDirection_=direction;
            phase_+=distance/(count*stride);phase_-=std::floor(phase_);
            for(int i=0;i<2;++i) {
                auto& f=feet_[i];double phase=phase_+i*.5;phase-=std::floor(phase);
                const double alignment=dot(direction,forward_);
                const double heel=radians(8)*alignment,push=radians(17)*alignment;
                if(phase<duty) {
                    const double contact=phase/duty;
                    f.lift=std::max(0.,f.lift-(1.6+.12*speed)*h);
                    f.planted=f.lift==0;
                    f.roll=heel*(1-smoothstep(0,.20,contact))-push*smoothstep(.64,1,contact);
                    continue;
                }
                const double u=(phase-duty)/(1-duty);
                if(f.planted) {f.start=f.point;f.startForward=f.forward;f.initialLift=f.lift;f.planted=false;}
                const auto hipProjection=socket(center,forward_,i)-forward_*.089;
                const auto target=hipProjection+direction*((1-phase+duty*.5)*stride);
                const double t=smoothstep(0,1,u);
                f.point=towards(f.point,f.start+(target-f.start)*t,(2.8+2.9*speed)*h);
                // Keep the airborne ankle within a natural arc around the hip,
                // including on an abrupt reversal at running speed.
                const auto offset=tangent(f.point-hipProjection,up);
                const double reach=mix(.48,.57,smoothstep(2.5,8.,speed_));
                const double excursion=length(offset);
                if(excursion>reach) f.point+=offset*(reach/excursion-1);
                f.forward=turn(f.startForward,forward_,up,pi*t);
                f.roll=mix(-push,heel,smoothstep(.02,.83,u));
                f.lift=f.initialLift*(1-t)+16*u*u*(1-u)*(1-u)*mix(.095,.20,smoothstep(2,7,speed_));
            }
        } else {
            // Finish the last step, then bring a trailing or twisted foot in
            // one at a time. Looking around inside the neck range leaves both planted.
            for(auto& f:feet_) f.roll*=std::exp(-20*h);
            if(moving_) for(auto& f:feet_) if(!f.planted) {
                f.start=f.point;f.startForward=f.forward;f.initialLift=f.lift;f.progress=0;
            }
            if(feet_[0].planted && feet_[1].planted) {
                std::array<double,2> error{};
                for(int i=0;i<2;++i) {
                    error[i]=length(tangent(feet_[i].point-socket(center,forward_,i),up))+
                        .20*(1-clamp(dot(feet_[i].forward,forward_),-1.,1.));
                }
                const int i=error[1]>error[0] ? 1 : 0;
                if(error[i]>.085) {
                    auto& f=feet_[i];f.start=f.point;f.startForward=f.forward;f.initialLift=0;f.progress=0;f.planted=false;
                }
            }
            for(int i=0;i<2;++i) {
                auto& f=feet_[i];if(f.planted) continue;
                f.progress=std::min(1.,f.progress+h/.23);const double t=smoothstep(0,1,f.progress);
                f.point=f.start+(socket(center,forward_,i)-f.start)*t;
                f.forward=turn(f.startForward,forward_,up,pi*t);
                f.lift=f.initialLift*(1-t)+.055*std::sin(pi*f.progress);
                f.planted=f.progress>=1;
            }
        }
        moving_=walking;
    }
    lastBase_=base;
    const auto right=normalized(cross(forward_,up));
    const auto local=[&](Vec3 d){return Vec3{dot(d,right),dot(d,up),-dot(d,forward_)};};
    ExplorerPose pose{};pose.visible=true;pose.origin=base;pose.forward=forward_;pose.up=up;
    constexpr double thigh=.46,shin=.445;
    const double wave=activity_*std::sin(tau*phase_),bounce=activity_*.019*std::cos(2*tau*phase_);
    // Follow the weight-bearing layer, including the local terrain mesh offset.
    const double support=grounded ? clamp(dot(surface(base).support-base,up),-.20,.18) : 0;
    pose.pelvis={-.017*wave,.995+bounce+support+frame.stepOffset,.104};
    for(int i=0;i<2;++i) {
        const double side=i ? 1. : -1.;
        auto& b=pose.boots[i];
        if(grounded) {
            const auto& f=feet_[i];
            const auto toeHeading=rotate(f.forward,up,-side*radians(7));
            b=fitBoot(f.point,toeHeading,up,f.lift,f.roll,surface);b.planted=f.planted;
            // At a ledge the predicted step may be over a different floor.
            // Keep the leg on the walker's side of a drop whenever possible.
            const auto reachable=[&](Vec3 sole){return std::abs(dot(sole-base,up)-f.lift)<.60;};
            if(!reachable(b.sole)) {
                const auto inset=base+right*(side*.062)-forward_*.045;
                b=fitBoot(inset,forward_,up,f.lift,0,surface);b.planted=f.planted;
                if(!reachable(b.sole)) {b={inset,right,up,forward_,false};}
            }
            b.sole=local(b.sole-base);b.right=local(b.right);b.normal=local(b.normal);b.forward=local(b.forward);
        } else {
            b={{side*.115,frame.swimming ? .23 : .105,.10+side*.08},{1,0,0},{0,1,0},{0,0,-1},false};
        }
        pose.ankle[i]=b.sole+b.normal*.117;
        const auto socketOffset=Vec3{side*.105,0,side*wave*.025};
        const auto flat=pose.pelvis+socketOffset-pose.ankle[i];
        const double span=thigh+shin-.005;
        pose.pelvis.y=std::min(pose.pelvis.y,pose.ankle[i].y+std::sqrt(std::max(.01,span*span-flat.x*flat.x-flat.z*flat.z)));
    }
    for(int i=0;i<2;++i) {
        const double side=i ? 1. : -1.;
        pose.hip[i]=pose.pelvis+Vec3{side*.105,0,side*wave*.025};
        pose.knee[i]=joint(pose.hip[i],pose.ankle[i],{side*.07,0,-1},thigh,shin);
    }
    poseArms(pose,frame,wave,bounce);
    if(inWater_>0) poseSwimmer(pose,grounded);
    poseHands(pose);
    poseSword(pose,frame,wave);
    return pose;
}

ExplorerPose standingOpponent(const BodyFrame& frame,double time,const BodySurface& surface) {
    // A replacement is a fresh stance, even when the new position is less
    // than a stride away. Both boots use the same fitting as the explorer.
    auto pose=ExplorerGait{}.update({frame.eye,frame.up,frame.forward},0,surface);
    const double inhale=std::sin(time*1.57),sway=std::sin(time*.88);
    for(int i=0;i<2;++i) {
        const double side=i ? 1. : -1.;
        const auto shoulder=pose.pelvis+Vec3{side*.207+.005*sway,.471+.004*inhale,-.025-.003*inhale};
        const auto elbow=shoulder+normalized({side*.051,-.30,.034})*.305;
        const auto fore=normalized({side*.008,-.25,-.096+side*.012+.005*sway});
        pose.shoulder[i]=shoulder;pose.elbow[i]=elbow;pose.wrist[i]=elbow+fore*.272;
        pose.hands[i].forward=fore;
        pose.hands[i].dorsal=normalized(tangent({side,0,-.25},fore));
    }
    return pose;
}

namespace {
constexpr double upperArm=.305,forearm=.272;
Vec3 blend(Vec3 a,Vec3 b,double t) {return a+(b-a)*t;}
double handYaw(const ExplorerPose& pose,Vec3 heading) {
    const auto lateral=cross(pose.forward,pose.up);
    return clamp(std::atan2(dot(heading,lateral),dot(heading,pose.forward)),-radians(19),radians(19));
}
struct HandView {
    Vec3 right,up,forward;
    HandView(const ExplorerPose& pose,Vec3 heading,double pitch) {
        const double yaw=handYaw(pose,heading);
        right={std::cos(yaw),0,std::sin(yaw)};
        forward=rotate({std::sin(yaw),0,-std::cos(yaw)},right,pitch);
        up=cross(right,forward);
    }
};

// Shoulder elevation, forearm elevation and inward yaw in degrees. Interpolate
// joint angles in body space so looking past the hands never pulls them back
// towards the camera or straightens an elbow to the end of its reach.
struct ArmAngles {
    double upper,lower,inward;
};
ArmAngles interpolate(ArmAngles a,ArmAngles b,double t) {
    return {mix(a.upper,b.upper,t),mix(a.lower,b.lower,t),mix(a.inward,b.inward,t)};
}
// Transfer the left arm to its resting animation while the hand is fully
// constrained to the case, so reversing at any point uses the same path.
bool freeArm(int i,double phase) {return i==0 && phase>=SwordPose::clearCase;}
}
void ExplorerGait::poseHeld(ExplorerPose& p,double step,double wave,double weight,const SwordMotion& motion) const {
    const double down=smoothstep(0,radians(65),-handPitch_);
    const double high=smoothstep(0,radians(60),handPitch_);
    const double yaw=.35*degrees(handYaw(p,handHeading_));
    const double run=activity_*smoothstep(2.5,7.5,speed_);
    const double breath=std::sin(handTime_*1.62),drift=std::sin(handTime_*2.12+.87);
    auto angles=interpolate({-2,17,22},{-9,20,20},activity_);
    angles=interpolate(angles,{-21,25,20},run);
    angles=interpolate(angles,{-58,-6,18},down);
    angles=interpolate(angles,{16,33,19},high);

    // Animate the whole chain. The sweep travels across the view before the
    // elbow settles, while the other poses retain their own pitch response.
    const auto [windup,slash,follow,thrust,block]=motion;
    angles=interpolate(angles,{13-47*down+17*high,-7-17*down+24*high,31},slash);
    angles=interpolate(angles,{15-52*down+16*high,-2-22*down+20*high,52},thrust);
    angles=interpolate(angles,{6-46*down+17*high,21-44*down+18*high,11},block);
    const double elevation=radians(clamp(angles.upper-7*windup-10*follow+(.9+2.6*run)*wave+.7*breath,-66.,42.));
    const double pitch=radians(clamp(angles.lower+6*windup-9*follow+1.6*wave+.8*drift+verticalLag_*110,-42.,46.));
    const double yawIn=radians(clamp(angles.inward-9*windup-yaw+1.2*drift,2.,57.));
    const auto direction=[](double angle,double inward) {
        return Vec3{-std::sin(inward)*std::cos(angle),std::sin(angle),-std::cos(inward)*std::cos(angle)};
    };
    // Keep the elbow just outside the jacket. Blending bone directions
    // preserves both segment lengths through the transition.
    const Vec3 shoulder{.215-.045*slash,1.48+step+.021*high-.018*down+.003*breath,
                        .103-.011*wave+.033*windup-.085*slash-.146*thrust+.026*block};
    const double lateral=.065-.006*run+.004*drift+.024*windup-.070*slash-.035*thrust-.027*block;
    const double radius=std::sqrt(upperArm*upperArm-lateral*lateral);
    const Vec3 upper{lateral,radius*std::sin(elevation),-radius*std::cos(elevation)};
    const auto lower=direction(pitch,yawIn)*forearm;
    const auto oldUpper=p.elbow[1]-p.shoulder[1],oldLower=p.wrist[1]-p.elbow[1];
    p.shoulder[1]=blend(p.shoulder[1],shoulder,weight);
    p.elbow[1]=p.shoulder[1]+normalized(blend(oldUpper,upper,weight))*upperArm;
    p.wrist[1]=p.elbow[1]+normalized(blend(oldLower,lower,weight))*forearm;

    // Bind the prop to the palm throughout each action. Wrist offsets are
    // relative to the forearm, independent of the camera's full pitch.
    auto& hand=p.hands[1];
    const auto forward=direction(pitch-radians(9+7*slash+6*thrust+13*block),
                                 yawIn+radians(9-29*slash+17*thrust-20*block));
    const double roll=radians(33+1.2*drift+1.4*wave+8*windup-105*slash+40*thrust-89*block);
    const auto across=rotate(normalized(tangent({0,1,0},forward)),forward,roll);
    const auto arc=blend(cross(hand.dorsal,hand.forward),across,weight)+Vec3{-.54,.50,.22}*(4*weight*(1-weight));
    hand.forward=normalized(blend(hand.forward,forward,weight));
    hand.dorsal=normalized(cross(hand.forward,arc));
    hand.grip=1;
    hand.spread=0;
    const auto axis=cross(hand.dorsal,hand.forward);
    const auto handle=p.wrist[1]+hand.forward*.073-hand.dorsal*.032;
    const double twist=mix(std::atan(.32),-1.49+.72*block+.45*slash,weight);
    p.gear.sword={handle+axis*SwordPose::handleOffset,axis,rotate(hand.dorsal,axis,twist)};
}
void ExplorerGait::poseArms(ExplorerPose& p,const BodyFrame& frame,double wave,double bounce) const {
    const HandView view(p,handHeading_,handPitch_);
    const double down=smoothstep(radians(24),radians(83),-handPitch_);
    const double high=smoothstep(radians(24),radians(84),handPitch_);
    const double breath=std::sin(1.62*handTime_);
    const double run=activity_*smoothstep(2.5,7.5,speed_);
    const Vec3 eye{0,Explorer::eyeHeight+frame.stepOffset,-headLean(frame.lookPitch)};
    p.handLift=handLift_*(1-inWater_);
    for(int i=0;i<2;++i) {
        const double side=i ? 1. : -1.;
        // The dominant hand leads on the way up. Roll the shoulders forward
        // to let both hands reach the lower corners of the field of view.
        const bool relaxed=freeArm(i,swordPhase_);
        const double lift=relaxed ? 0. : handLift_+side*.36*handLift_*(1-handLift_);
        const double sway=std::sin(2.21*handTime_+side*.93);
        // Let the free arm swing opposite the stride without following the
        // small corrections made by the boot solver on rough ground.
        const double swing=relaxed ? .016+.007*sway-(.10+.052*run)*activity_*std::cos(tau*phase_)
                                   : clamp((p.boots[i].sole.z-.015)*.70,-.24,.24);
        auto& shoulder=p.shoulder[i];
        shoulder={side*.218,1.449+.32*bounce+frame.stepOffset+lift*(.025+.10*high+.004*breath),
                  .198-side*wave*.018-lift*(.13+.065*high)};
        // Leave room for the case at the left hip.
        const auto resting=shoulder+normalized({side*.060,-.292,.010-swing*.50})*upperArm+
                                    normalized({i ? .020 : -.065,-.236,-.107-swing*.70})*forearm;
        const double reach=.410+.20*down-.016*run-side*.014+.006*sway+.095*swing;
        const double spread=.222+.053*down+.008*sway+.008*run;
        const double dip=.201+.013*side-.16*down-.146*high-.012*run;
        const auto raised=eye+view.forward*reach+view.right*(side*spread+.013*wave)+
            view.up*(-dip+.008*breath+.005*sway+.50*bounce+verticalLag_);
        const auto arc=Vec3{side*(.042+.045*high),-.020,-.084-.155*high}*(4*lift*(1-lift));
        const auto target=resting+(raised-resting)*lift+arc;
        const auto direction=target-shoulder;
        // Preserve a small bend even at the limit of reach.
        p.wrist[i]=shoulder+normalized(direction)*clamp(length(direction),.155,upperArm+forearm-.008);
        p.elbow[i]=joint(shoulder,p.wrist[i],{side*.57,-1,.65},upperArm,forearm);
    }
}

void ExplorerGait::poseHands(ExplorerPose& p) const {
    const HandView view(p,handHeading_,handPitch_);
    for(int i=0;i<2;++i) {
        const double lift=freeArm(i,swordPhase_) ? 0. : p.handLift;
        const double side=i ? 1. : -1.;
        auto& hand=p.hands[i];
        const auto fore=normalized(p.wrist[i]-p.elbow[i]);
        const double relax=std::sin(2.43*handTime_+side*1.4);
        const double tilt=.74-.038*side+.055*relax-.26*smoothstep(.6,1.5,handPitch_);
        const auto raised=normalized(view.forward*std::cos(tilt)+view.up*std::sin(tilt)-view.right*(side*.18));
        hand.forward=normalized(fore*(1-lift)+raised*lift);
        const double roll=-.30+.052*side+.080*relax;
        const auto back=view.up*std::cos(roll)+view.right*(side*std::sin(roll));
        hand.dorsal=normalized(tangent(p.torsoRight*(side*(1-lift))+back*lift,hand.forward));
        hand.spread=mix(.36,.16,inWater_)+lift*(.64+.07*relax);
        // The little finger closes farther than the index finger. A small
        // stagger in the flexion wave keeps the fingers from moving as a fan.
        constexpr std::array relaxed{.55,.95,1.16,1.34,1.52};
        constexpr std::array ready{.65,.39,.57,.74,.96};
        for(int j=0;j<5;++j) {
            const double flex=.11*std::sin(2.9*handTime_+side*.77-j*.64)+.09*relax;
            hand.curl[j]=mix(relaxed[j],.19,inWater_)+lift*(ready[j]-relaxed[j]+flex);
        }
    }
}

void ExplorerGait::poseSword(ExplorerPose& p,const BodyFrame& frame,double wave) const {
    const double phase=swordPhase_;
    const double reach=smoothstep(.01,.29,phase),slide=smoothstep(SwordPose::leaveCase,SwordPose::clearCase,phase);
    // Give the longer diagonal sweep a little more time to settle.
    const double progress=smoothstep(SwordPose::clearCase,1.,phase);
    const double free=progress+.65*progress*(1-progress)*(1-progress);
    const double hold=smoothstep(0.,.28,phase),release=smoothstep(.69,.97,phase);
    const double brace=hold*(1-release),step=frame.stepOffset;
    auto& gear=p.gear;gear.phase=phase;
    const auto back=cross(p.torsoRight,p.torsoUp);
    const auto local=[&](Vec3 v){return p.torsoRight*v.x+p.torsoUp*v.y+back*v.z;};
    // The belt follows the pelvis over bumps. During contact the arms carry
    // the case instead. Its return to the belt must not pull the hands along.
    struct Contact {Vec3 mouth,axis,along,dorsal;};
    const auto contactAt=[&](double amount) {
        const auto mouth=blend(p.pelvis+local({-.202,.106,-.136}),{-.204,1.10+step,-.213},amount);
        const auto axis=normalized(blend(local({-.065,-.80,.60+.052*wave}),{-.56,-.56,.60},amount));
        const auto along=normalized(tangent(blend(local({-.92,-.24,-.57}),{-.78,.10,-.58},amount),axis));
        return Contact{mouth,axis,along,cross(along,axis)};
    };
    const auto belt=contactAt(brace);
    gear.scabbard={belt.mouth,belt.axis,normalized(belt.dorsal+belt.along*.32)};
    if(phase==1) {
        poseHeld(p,step,wave,1,frame.swordMotion);
        return;
    }
    gear.sword=gear.scabbard;
    if(phase==0) return;

    // The free hand steadies the case. The other hand follows the grip.
    // Blend wrists first and solve both elbows afterwards, preserving lengths.
    const auto place=[&](int i,Vec3 shoulder,Vec3 target,Vec3 pole,Vec3 forward,Vec3 top,double weight,double closed) {
        if(weight==0) return;
        const double bend=4*weight*(1-weight);
        auto& hand=p.hands[i];
        hand.forward=normalized(blend(hand.forward,forward,weight)+Vec3{0,0,-.55*bend});
        const auto roll=blend(hand.dorsal,top,weight)+(i ? Vec3{0,.54,-.45} : Vec3{-.65,.32,0})*bend;
        hand.dorsal=normalized(tangent(roll,hand.forward));
        hand.grip=closed;
        hand.spread*=1-closed;
        p.shoulder[i]=blend(p.shoulder[i],shoulder,weight);
        const double arc=freeArm(i,phase) ? .081 :
            .144+mix(.125*activity_,.235*smoothstep(.35,1.52,handPitch_),p.handLift);
        const auto path=blend(p.wrist[i],target,weight)+Vec3{i ? .069 : -.076,.045,-arc}*bend;
        p.wrist[i]=towards(p.shoulder[i],path,.573);
        p.elbow[i]=joint(p.shoulder[i],p.wrist[i],blend({i ? .57 : -.57,-1,.65},pole,weight),upperArm,forearm);
    };
    const auto [mouth,axis,along,dorsal]=release>0 ? contactAt(hold) : belt;
    const auto left=normalized(tangent({0,-.48,-.88},axis));
    const auto outer=cross(left,axis);
    place(0,{-.228,1.49+step,.134},mouth+axis*.064-left*.074+outer*.047,
          {-.25,-.35,1},left,outer,brace,smoothstep(.16,.28,phase)*(1-smoothstep(.67,.83,phase)));

    // Keep the tip on the centre line until clear. The arc turns in front
    // of the body before the wrist starts following the gaze.
    const auto grip=mouth-axis*(SwordPose::handleOffset+slide*(SwordPose::extent+.035));
    const auto wrist=grip-along*.073+dorsal*.032;
    const auto shoulder=blend({.16,1.43+step,.04},{.214,1.465+step,-.024},slide);
    place(1,shoulder,wrist,blend({1,-1,-.08},{1,-.28,0},slide),
          along,dorsal,reach,smoothstep(.22,SwordPose::leaveCase,phase));
    gear.sword.origin=grip+axis*SwordPose::handleOffset;
    if(free>0) poseHeld(p,step,wave,free,frame.swordMotion);
}
} // namespace planet
