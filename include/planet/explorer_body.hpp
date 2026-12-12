#pragma once
#include "planet/math.hpp"
#include <array>
#include <functional>
#include <vector>

namespace planet {
// Eye and footprint anchors are planet-space metres. Pose geometry uses right,
// up and back about the point an eye height below the observer.
struct BodyFrame {
    Vec3 eye,up,forward;
    bool grounded=true,swimming=false,flying=false;
    Vec3 swimDrive{}; // Intentional propulsion in world metres per second, excluding the current.
    double waterDepth=4;
    double stepOffset=0; // Torso follows the eyes through a change in footing.
    double lookPitch=0;
    bool handsRaised=false;
};
inline double headLean(double pitch) {return .225*smoothstep(radians(25),radians(82),-pitch);}
struct BodyContact {
    Vec3 support;
    double snowSink;
    BodyContact(Vec3 point,double sink=0) : support(point),snowSink(sink) {}
};
using BodySurface=std::function<BodyContact(Vec3)>;
struct BootPose {
    Vec3 sole,right,normal,forward;
    bool planted=false;
};
struct HandPose {
    Vec3 forward,dorsal; // From the wrist to the knuckles, and out of the back of the hand.
    std::array<double,5> curl{}; // Total flexion in radians, thumb through little finger.
    double spread=0;
};
struct ExplorerPose {
    bool visible=false;
    Vec3 origin,up,forward,pelvis;
    Vec3 torsoUp{0,1,0},torsoRight{1,0,0};
    double crawl=0;
    std::array<Vec3,2> hip,knee,ankle,shoulder,elbow,wrist;
    std::array<BootPose,2> boots;
    std::array<HandPose,2> hands;
    double handLift=0;
};
// Bottom perimeter of the leather boot, in lateral and forward metres from the ankle.
inline constexpr std::array<std::array<double,2>,10> bootOutline{{
    {-.052,-.096},{-.063,-.038},{-.067,.107},{-.054,.175},{-.028,.199},
    {.033,.196},{.059,.170},{.066,.095},{.057,-.055},{.044,-.096}}};
class ExplorerGait {
public:
    void reset();
    ExplorerPose update(const BodyFrame& frame,double seconds,const BodySurface& surface);
private:
    void poseArms(ExplorerPose& pose,const BodyFrame& frame,double wave,double bounce) const;
    void poseHands(ExplorerPose& pose) const;
    void poseSwimmer(ExplorerPose& pose,bool grounded) const;
    struct Foot {
        Vec3 point,start,forward,startForward;
        double lift=0,roll=0,initialLift=0,progress=1;
        bool planted=true;
    };
    Vec3 lastBase_{},forward_{},lastDirection_{};
    std::array<Foot,2> feet_{};
    double phase_=0,activity_=0,speed_=0;
    double inWater_=0,crawl_=0,swimPhase_=0,swimPitch_=0;
    Vec3 handHeading_{};
    double handPitch_=0,handLift_=0,liftSpeed_=0,handTime_=0,verticalLag_=0;
    bool initialized_=false,moving_=false,supported_=false;
};
struct BodyVertex {Vec3 point,normal;};
struct BodyFace {std::array<BodyVertex,3> vertices;Color color;bool head;};
void makeExplorerMesh(const ExplorerPose& pose,std::vector<BodyFace>& faces);
}
