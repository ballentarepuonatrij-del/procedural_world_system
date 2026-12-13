#pragma once
#include "planet/surface_detail.hpp"
#include <memory>

namespace planet {
class ObjectContacts;
class Hydrology;
class WaterMotion;
struct LiquidSample;
struct Input { double forward{}, right{}, vertical{}; bool sprint{}, jump{}; };
// One temporary actor in planet coordinates. Changing the view or streaming a
// new terrain patch must not move it. Not part of the saved world.
struct PassiveOpponent {
    Vec3 up,forward;
    double elevation;
    bool underground;
    Vec3 position(double radius) const {return up*(radius+elevation);}
    Vec3 constrain(Vec3 observer,double feet,double radius,Vec3 travel) const;
};
class Explorer {
    friend class StateCodec;
public:
    explicit Explorer(const World& world);
    void update(const World& world, const Input& input, double dt,const Hydrology* water=nullptr,const WaterMotion* motion=nullptr,const Flora* flora=nullptr,bool wavesMoving=true);
    bool toggleCaveRope(const World& world);
    bool placeOpponent(const World& world,const Hydrology* water=nullptr,const Flora* flora=nullptr);
    const std::optional<PassiveOpponent>& opponent() const {return opponent_;}
    void clearOpponent() {opponent_.reset();}
    const CaveSite* nearbyCave() const { return cave_ ? &*cave_ : nullptr; }
    bool onCaveRope() const { return ropeDistance_>=0; }
    bool handsFree() const {return !flying && !swimming_ && !onCaveRope();}
    void updateImmersion(const LiquidSample& liquid);
    void look(double horizontal, double vertical);
    void teleport(const World& world, Vec3 direction,const Hydrology* water=nullptr);
    void dive(const World& world,Vec3 direction,double depth,const Hydrology* water=nullptr,const WaterMotion* motion=nullptr);
    Vec3 up() const { return up_; }
    Vec3 forward() const { return heading_*std::cos(pitch_) + up_*std::sin(pitch_); }
    Vec3 horizontalForward() const { return heading_; }
    Vec3 right() const { return normalized(cross(heading_,up_)); }
    double altitude() const { return altitude_; }
    double stepViewOffset() const {return flying || onCaveRope() ? 0 : stepViewOffset_;}
    double heading() const { return std::atan2(dot(heading_,east(up_)),dot(heading_,north(up_))); }
    double pitch() const { return pitch_; }
    std::optional<double> objectSupport(Vec3 up,double ceiling) const;
    bool grounded() const { return grounded_; }
    bool underground() const { return underground_; }
    bool swimming() const { return swimming_; }
    Vec3 swimDrive() const {return swimDrive_;}
    bool underwater() const { return underwater_; }
    bool flying = false;
    double flightSpeed = 250.0;
    static constexpr double eyeHeight = 1.75;
private:
    void step(const World& world, const Input& input, double dt,const Hydrology* water,const WaterMotion* motion,const Flora* flora,bool wavesMoving);
    void refreshObstacles(const World& world,const Hydrology* water,const Flora* flora);
    std::shared_ptr<const ObjectContacts> contacts_;
    std::uint64_t contactWaterRevision_=0,contactWaterSteps_=0;
    double stepViewOffset_=0;
    bool onStone_=false;
    std::vector<SurfaceObject> obstacles_;
    Vec3 obstacleAnchor_{};
    std::uint64_t obstacleSeed_=0;
    unsigned obstacleModules_=~0U;
    double obstacleFloraDay_=-1;
    bool obstacleYoung_=false;
    std::optional<CaveSite> cave_;
    std::optional<PassiveOpponent> opponent_;
    double ropeDistance_=-1;
    Vec3 up_, heading_;
    Vec3 swimVelocity_{},swimDrive_{};
    double altitude_ = 0, pitch_ = 0, verticalSpeed_ = 0;
    bool grounded_ = true, jumpHeld_ = false, underground_=false,swimming_=false,underwater_=false;
};
} // namespace planet
