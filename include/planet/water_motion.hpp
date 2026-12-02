#pragma once
#include "planet/weather.hpp"
#include "planet/ice.hpp"

namespace planet {
class Hydrology;
// Stress in N/m2, wind at a prescribed 10 m reference height, velocity in m/s.
Wind2 windStress(Wind2 wind,Wind2 current={});
double waveFrequency(double waveNumber,double depth,double gravity=standardGravity);
Wind2 advanceSlab(Wind2 current,Wind2 stress,double mixedDepth,double coriolis,double drag,double seconds);
double waterPressure(double airPressure,double depth,bool ocean,double gravity=standardGravity);
// Wavelengths at the centres of the directional spectrum, in metres.
inline constexpr std::array<double,6> waveBands{8,24,72,150,300,560};
struct WaveSurface { double height{}; Vec3 gradient{}; double whitecap{},verticalSpeed{}; };
struct SwashSample {
    double rise=0,previousRise=0,blend=0,foam=0;
};
// Local, visual excursion about a reservoir's still-water level.
struct ShoreWaves {
    static constexpr double reach=36;
    static constexpr double maxRise(bool ocean) {return ocean ? 3.5 : .18;}
    static double amplitude(double height,bool ocean) {
        return ocean ? std::min(1.1,height*1.65)+2.4*smoothstep(2.,12.,height) : std::min(maxRise(false),height*.75);
    }
    Vec3 origin,east,north;
    double radius=0,height=0;
    struct Band {double weight=0,phase=0,previousCos=1,previousSin=0;};
    std::array<Band,waveBands.size()> bands{};
    SwashSample sample(Vec3 up,double depth,bool ocean,double distance,double open,double spacing,double sill=0) const;
};
struct LiquidSample {
    bool present=false,ocean=false,river=false;
    double bed{},level{},depth{},sediment{};
    Vec3 current{};
    IceSample ice;
    double surfaceVerticalSpeed=0,orbitalWaveNumber=0;
    double surfaceLevel=0; // visible water/ice top; liquid level is below a closed lid
};
class WaterMotion {
    friend class StateCodec;
public:
    WaterMotion(const World& world,Vec3 observer);
    void synchronize(const World& world,const Weather& weather,Vec3 observer);
    void step(const World& world,const Weather& weather,double seconds);
    void advanceClock(double seconds);
    void setWindExperiment(std::optional<double> speed);
    std::optional<double> windExperiment() const { return experiment_; }
    Vec3 windAt(const Weather& weather,Vec3 unit) const;
    WaveSurface waves(Vec3 unit,double depth,bool ocean=true,double minimumWavelength=0) const;
    static double depthLimit(double depth) {return .35*std::max(0.,depth);}
    ShoreWaves shoreWaves() const;
    Vec3 current(Vec3 unit,double belowSurface=0) const;
    Vec3 forcingWind() const { return wind_; }
    bool enabled() const { return enabled_; }
    double significantHeight() const {return enabled_ ? height_ : 0;}
    double displacementBound() const {return enabled_ ? std::max(amplitudeBound_,ShoreWaves::amplitude(height_,true)) : 0;}
    double orbitalWaveNumber() const {return orbitalK_;}
    double meanWavePeriod() const {return enabled_ ? meanPeriod_ : 0;} // spectral mean period in seconds, zero for a flat surface
    double seconds() const { return time_; }
    double mixedDepth() const { return mixedDepth_; }
    const std::vector<Vec3>& probes() const { return probes_; }
private:
    struct Component { Vec3 direction{}; double k{},omega{},phase{},variance{}; };
    static constexpr std::size_t directions=8,count=directions*waveBands.size();
    std::array<Component,count> waves_{};
    std::array<double,count> targets(Vec3 wind) const;
    void surveyFetch(const World& world);
    void initializeBands(double depth);
    void prepareSurface();
    struct Term {Vec3 waveVector;double phase,amplitude,harmonic,omega;};
    struct SurfaceBand {std::array<Term,directions> terms{};std::size_t size=0;};
    std::array<SurfaceBand,waveBands.size()> surface_{};
    double height_=0,amplitudeBound_=0,inlandScale_=0,meanPeriod_=0,orbitalK_=0;
    std::array<double,directions> fetch_{};
    unsigned fetchGeometry_=0;
    Config config_;
    Vec3 anchor_,east_,north_,wind_{};
    Wind2 current_{};
    std::vector<Vec3> probes_;
    std::optional<double> experiment_;
    double time_=0,mixedDepth_=15;
    bool enabled_=false,initialized_=false,oceanHere_=false;
    std::shared_ptr<const RiverNetwork> circulation_;
    bool globalFlow_=false;
};
LiquidSample liquidAt(const World& world,const Hydrology* water,const WaterMotion* motion,Vec3 unit);
} // namespace planet
