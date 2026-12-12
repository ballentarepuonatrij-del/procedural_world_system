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
    handPitch_+=(frame.lookPitch-handPitch_)*(1-std::exp(-16*dt));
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

namespace {
struct HandView {
    Vec3 right,up,forward;
    HandView(const ExplorerPose& pose,Vec3 heading,double pitch,double weight=1) {
        const auto lateral=cross(pose.forward,pose.up);
        const double yaw=weight*clamp(std::atan2(dot(heading,lateral),dot(heading,pose.forward)),-radians(19),radians(19));
        right={std::cos(yaw),0,std::sin(yaw)};
        forward=rotate({std::sin(yaw),0,-std::cos(yaw)},right,pitch);
        up=cross(right,forward);
    }
};
}
void ExplorerGait::poseArms(ExplorerPose& p,const BodyFrame& frame,double wave,double bounce) const {
    constexpr double upper=.305,lower=.272;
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
        const double lift=handLift_+side*.36*handLift_*(1-handLift_);
        const double sway=std::sin(2.21*handTime_+side*.93);
        const double swing=clamp((p.boots[i].sole.z-.015)*.70,-.24,.24);
        auto& shoulder=p.shoulder[i];
        shoulder={side*.218,1.449+.32*bounce+frame.stepOffset+lift*(.025+.10*high+.004*breath),
                  .198-side*wave*.018-lift*(.13+.065*high)};
        const auto resting=shoulder+normalized({side*.060,-.292,.010-swing*.50})*upper+
                                    normalized({side*.020,-.236,-.107-swing*.70})*lower;
        const double reach=.410+.20*down-.016*run-side*.014+.006*sway+.095*swing;
        const double spread=.222+.053*down+.008*sway+.008*run;
        const double dip=.201+.013*side-.16*down-.146*high-.012*run;
        const auto raised=eye+view.forward*reach+view.right*(side*spread+.013*wave)+
            view.up*(-dip+.008*breath+.005*sway+.50*bounce+verticalLag_);
        const auto arc=Vec3{side*(.042+.045*high),-.020,-.084-.155*high}*(4*lift*(1-lift));
        const auto target=resting+(raised-resting)*lift+arc;
        const auto direction=target-shoulder;
        // Preserve a small bend even at the limit of reach.
        p.wrist[i]=shoulder+normalized(direction)*clamp(length(direction),.155,upper+lower-.008);
        p.elbow[i]=joint(shoulder,p.wrist[i],{side*.57,-1,.65},upper,lower);
    }
}

void ExplorerGait::poseHands(ExplorerPose& p) const {
    const HandView view(p,handHeading_,handPitch_);
    const double lift=p.handLift;
    for(int i=0;i<2;++i) {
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
    const auto blend=[](Vec3 a,Vec3 b,double t){return a+(b-a)*t;};
    const double phase=swordPhase_;
    const double reach=smoothstep(.01,.29,phase),slide=smoothstep(SwordPose::leaveCase,SwordPose::clearCase,phase);
    // Give the longer diagonal sweep a little more time to settle.
    const double progress=smoothstep(SwordPose::clearCase,1.,phase);
    const double free=progress+.65*progress*(1-progress)*(1-progress);
    const double brace=smoothstep(0.,.28,phase)*(1-smoothstep(.69,.97,phase));
    auto& gear=p.gear;gear.phase=phase;
    const auto back=cross(p.torsoRight,p.torsoUp);
    const auto local=[&](Vec3 v){return p.torsoRight*v.x+p.torsoUp*v.y+back*v.z;};
    const auto mouth=p.pelvis+local({-.202,.106,-.136})+Vec3{.008,.015,-.061}*brace;
    const auto axis=normalized(blend(local({-.065,-.80,.60+.052*wave}),{-.63,-.47,.62},brace));
    const auto along=normalized(tangent(local({-.92,-.24,-.57}),axis));
    const auto dorsal=cross(along,axis);
    gear.scabbard={mouth,axis,normalized(dorsal+along*.32)};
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
        const auto path=blend(p.wrist[i],target,weight)+Vec3{i ? .055 : -.043,.045,-.118}*bend;
        p.wrist[i]=towards(p.shoulder[i],path,.573);
        p.elbow[i]=joint(p.shoulder[i],p.wrist[i],blend({i ? .57 : -.57,-1,.65},pole,weight),.305,.272);
    };
    const double step=frame.stepOffset;
    const HandView look(p,handHeading_,handPitch_);
    if(free>0) {
        const auto target=p.wrist[0]+(look.right*(-.035)+look.up*(-.043))*free;
        p.wrist[0]=towards(p.shoulder[0],target,.57);
        p.elbow[0]=joint(p.shoulder[0],p.wrist[0],{-.57,-1,.65},.305,.272);
        for(auto& curl:p.hands[0].curl) curl+=.42*free;
        p.hands[0].spread*=1-.34*free;
    }
    const auto left=normalized(tangent({.10,-.33,-1},axis));
    const auto outer=cross(left,axis);
    place(0,{-.218,1.43+step,.10},mouth+axis*.064-left*.074+outer*.047,
          {-.86,-.70,.5},left,outer,brace,smoothstep(.16,.28,phase)*(1-smoothstep(.67,.83,phase)));

    // Keep the tip on the centre line until clear. The arc turns in front
    // of the body before the wrist starts following the gaze.
    const HandView view(p,handHeading_,handPitch_*free,free);
    const auto facing=[&](Vec3 v){return view.right*v.x+view.up*v.y-view.forward*v.z;};
    const double breath=std::sin(handTime_*1.62),drift=std::sin(handTime_*2.12+.87);
    const double run=activity_*smoothstep(2.5,7.5,speed_);
    const double down=smoothstep(.10,1.30,-handPitch_);
    const double high=smoothstep(.20,1.42,handPitch_);
    // Swing around the line of the knuckles. Keeping that line independent
    // of the prop's roll avoids bending the wrist to turn the ornament.
    const Vec3 lifted{.52+.033*drift+.05*wave,.83+.028*breath,-.20+.042*wave-.10*run-.30*high};
    const auto fingers=normalized(facing(blend(along,{-.59-.05*drift-.04*wave,.18+.04*breath-.30*high,-.80},free)));
    const auto arc=blend(axis,lifted,free)+Vec3{-.54,.50,.22}*(4*free*(1-free));
    const auto direction=normalized(tangent(facing(arc),fingers));
    const auto top=cross(fingers,direction);
    const auto grip=mouth-axis*(SwordPose::handleOffset+slide*(SwordPose::extent+.035));
    const auto start=grip-fingers*.073+top*.032;
    const auto held=p.wrist[1]-view.right*.018+view.up*(.024-.015*run-.058*down)+view.forward*.036;
    const auto wrist=blend(start,held,free)+Vec3{.098,.06,-.049}*(4*free*(1-free));
    const auto shoulder=blend({.141,1.422+step,.015},{.214,1.465+step,.022},slide);
    const auto pole=blend({.46,-.75,-.13},{.65,.35,-.87},down*free);
    place(1,blend(shoulder,p.shoulder[1]+Vec3{0,0,.016},free),wrist,blend({.78,-.43,-1},pole,slide),
          fingers,top,reach,smoothstep(.22,SwordPose::leaveCase,phase));
    gear.sword.origin=grip+axis*SwordPose::handleOffset;
    if(free>0) {
        const auto handle=p.wrist[1]+fingers*.073-top*.032;
        const double roll=mix(std::atan(.32),-1.49,free);
        gear.sword={handle+direction*SwordPose::handleOffset,direction,rotate(top,direction,roll)};
    }
}
} // namespace planet
