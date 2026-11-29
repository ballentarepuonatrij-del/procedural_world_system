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
};
using BodySurface=std::function<Vec3(Vec3)>;
struct BootPose {
    Vec3 sole,right,normal,forward;
    bool planted=false;
};
struct ExplorerPose {
    bool visible=false;
    Vec3 origin,up,forward,pelvis;
    std::array<Vec3,2> hip,knee,ankle,shoulder,elbow,wrist;
    std::array<BootPose,2> boots;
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
    struct Foot {
        Vec3 point,start,forward,startForward;
        double lift=0,roll=0,initialLift=0,progress=1;
        bool planted=true;
    };
    Vec3 lastBase_{},forward_{},lastDirection_{};
    std::array<Foot,2> feet_{};
    double phase_=0,activity_=0,speed_=0;
    bool initialized_=false,moving_=false,supported_=false;
};
struct BodyVertex {Vec3 point,normal;};
struct BodyFace {std::array<BodyVertex,3> vertices;Color color;bool head;};
void makeExplorerMesh(const ExplorerPose& pose,std::vector<BodyFace>& faces);
}
