#include "planet/explorer_body.hpp"

namespace planet {
namespace {
constexpr Vec3 xAxis{1,0,0},yAxis{0,1,0},toe{0,0,-1};
Vec3 between(Vec3 a,Vec3 b,double t) {return a+(b-a)*t;}
// Wrist positions relative to the shoulder. A periodic Catmull-Rom curve
// carries the hand through entry, catch, underwater pull, exit and recovery.
Vec3 crawlHand(double phase) {
    constexpr std::array<Vec3,8> path{{
        {.035,.51,.005},{-.035,.538,-.105},{.05,.33,-.31},{.012,.00,-.43},
        {.060,-.33,-.29},{.105,-.48,-.015},{.255,-.19,.17},{.185,.22,.17}}};
    const double index=phase*path.size();
    const auto n=static_cast<std::size_t>(index);
    const double t=index-std::floor(index);
    const auto a=path[(n+7)%8],b=path[n%8],c=path[(n+1)%8],d=path[(n+2)%8];
    return b+((c-a)+((a*2-b*5+c*4-d)+(b*3-a-c*3+d)*t)*t)*(.5*t);
}
Vec3 armElbow(Vec3 wrist,Vec3 pole) {
    constexpr double upper=.305,lower=.272;
    const double d=length(wrist);
    const Vec3 axis=wrist/d;
    const double along=(upper*upper-lower*lower+d*d)/(2*d);
    const auto outward=normalized(pole-axis*dot(pole,axis));
    return axis*along+outward*std::sqrt(std::max(0.,upper*upper-along*along));
}
// Blending directions separately from bone lengths avoids shortening a limb
// half-way between the vertical scull and the extended crawl.
Vec3 blendBone(Vec3 land,Vec3 water,double t) {
    return normalized(between(normalized(land),normalized(water),t))*mix(length(land),length(water),t);
}
}
void ExplorerGait::poseSwimmer(ExplorerPose& p,bool grounded) const {
    const double t=inWater_,angle=tau*swimPhase_;
    const double lean=t*mix(radians(9),radians(81)-swimPitch_,crawl_);
    // Raise the recovering shoulder while the opposite arm pulls under the body.
    const double roll=-t*mix(radians(2),radians(23),crawl_)*std::sin(angle);
    p.torsoUp=rotate(yAxis,xAxis,-lean);p.torsoRight=rotate(xAxis,p.torsoUp,roll);
    const auto back=cross(p.torsoRight,p.torsoUp);
    const auto rig=[&](Vec3 v){return p.torsoRight*v.x+p.torsoUp*v.y+back*v.z;};
    const Vec3 dryChest=(p.shoulder[0]+p.shoulder[1])*.5;
    const Vec3 treadChest{0,1.432+.011*std::cos(2*angle),.19};
    const Vec3 proneChest=Vec3{0,1.545,0}-p.torsoUp*.175;
    const Vec3 chest=between(dryChest,between(treadChest,proneChest,crawl_),t);
    if(!grounded) p.pelvis=between(p.pelvis,chest-rig({0,.455,.094}),t);
    p.crawl=crawl_*t;
    for(int i=0;i<2;++i) {
        const double side=i ? 1. : -1.;
        const double cycle=swimPhase_+.5*i;
        const double phase=cycle-std::floor(cycle);
        const double scull=angle+side*.14;
        const Vec3 idleHand{.105+.142*std::cos(scull),-.17+.035*std::sin(2*scull),
                            -.385-.085*std::sin(scull)};
        auto wrist=between(idleHand,crawlHand(phase),crawl_);wrist.x*=side;
        const auto elbow=armElbow(wrist,{side, -.15,.78});
        const auto upper=p.elbow[i]-p.shoulder[i],fore=p.wrist[i]-p.elbow[i];
        p.shoulder[i]=chest+p.torsoRight*(side*.218);
        p.elbow[i]=p.shoulder[i]+blendBone(upper,rig(elbow),t);
        p.wrist[i]=p.elbow[i]+blendBone(fore,rig(wrist-elbow),t);

        if(grounded) continue;
        const double egg=tau*phase,kick=3*angle+i*pi;
        const auto treadThigh=normalized({side*(.37+.17*std::cos(egg)),-.73,-.49-.22*std::sin(egg)});
        const auto treadShin=normalized({side*(.10+.42*std::sin(egg)),-.73+.16*std::cos(egg),.42+.26*std::cos(egg)});
        const double swing=radians(12)*std::sin(kick),bend=radians(12)+radians(10)*std::sin(kick-.95);
        const auto thigh=normalized(between(treadThigh,{side*.035,-std::cos(swing),std::sin(swing)},crawl_))*.46;
        const auto shin=normalized(between(treadShin,{side*.025,-std::cos(swing+bend),std::sin(swing+bend)},crawl_))*.445;
        const auto dryThigh=p.knee[i]-p.hip[i],dryShin=p.ankle[i]-p.knee[i];
        p.hip[i]=p.pelvis+p.torsoRight*(side*.105);
        p.knee[i]=p.hip[i]+blendBone(dryThigh,rig(thigh),t);
        p.ankle[i]=p.knee[i]+blendBone(dryShin,rig(shin),t);
        const double turnout=side*mix(radians(21)+radians(12)*std::sin(egg),radians(5),crawl_);
        const auto right=rotate(xAxis,yAxis,-turnout);
        const auto forward=rotate(rotate(toe,yAxis,-turnout),right,-mix(radians(26),radians(68)-swing,t*crawl_)*t);
        auto& boot=p.boots[i];boot.right=rig(right);boot.forward=rig(forward);
        boot.normal=normalized(cross(boot.right,boot.forward));boot.sole=p.ankle[i]-boot.normal*.117;
        boot.planted=false;
    }
}
} // namespace planet
