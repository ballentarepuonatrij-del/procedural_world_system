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
        inWater_=frame.swimming ? 1. : 0.;crawl_=swimPitch_=swimPhase_=0;
    }
    if(grounded!=supported_) {plantBoth();supported_=grounded;lastBase_=base;}
    const double dt=clamp(seconds,0.,.15);
    const auto delta=tangent(base-lastBase_,up);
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
        const double allowance=frame.swimming ? 0. : walking ? radians(4) : radians(28);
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
        const double swing=clamp((pose.boots[i].sole.z-.015)*.70,-.24,.24);
        pose.shoulder[i]={side*.218,1.449+bounce*.32,.198-side*wave*.018};
        pose.elbow[i]=pose.shoulder[i]+Vec3{side*.060,-.292,.010-swing*.50};
        pose.wrist[i]=pose.elbow[i]+Vec3{side*.020,-.236,-.107-swing*.70};
    }
    if(inWater_>0) poseSwimmer(pose,grounded);
    return pose;
}
}
