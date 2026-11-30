#pragma once
#include "planet/hydrology.hpp"
#include "planet/navigation.hpp"
#include <filesystem>

namespace planet {
struct AcousticStrike {
    std::uint64_t key=0;
    double distance=0,pan=0,strength=0,age=0;
    Vec3 source{};
};
struct SoundScene {
    std::uint64_t seed=42;
    Vec3 listener{};
    Vec3 right{1,0,0};
    bool audible=false,underwater=false,sheltered=false;
    bool thunderEnabled=true;
    double volume=.55,wind=0,rain=0,water=0,rustle=0,windPan=0,waterPan=0;
    double temperature=288.15;
    std::vector<AcousticStrike> strikes;
    double stream=0,streamSize=0,streamPan=0,lapping=0,breakers=0;
    double wavePeriod=4;
    double freshwaterLapShare=0; // fraction of lapping from an inland shoreline
};
// Sound levels are perceptual controls, not calibrated sound-pressure levels.
SoundScene soundScene(const World& world,const Simulation& simulation,const Explorer& explorer,
                      double volume=.55,bool paused=false,bool globe=false);
// Retain the static shoreline between observations. Water, ice and heading stay live.
class SoundSceneSampler {
public:
    SoundScene sample(const World& world,const Simulation& simulation,const Explorer& explorer,
                      double volume=.55,bool paused=false,bool globe=false);
private:
    struct Shore { Vec3 edge{},wetPoint{}; double level=0,depth=0; bool ocean=false; };
    void waterSources(SoundScene& scene,const World& world,const Simulation& simulation,
                      const Explorer& explorer,const Sample& local);
    void survey(const World& world,Vec3 up,const Sample& local);
    std::array<Shore,8> shores_{};
    Config config_{};
    Vec3 anchor_{};
    unsigned geometry_=0;
};
double speedOfSound(double temperatureK);
double thunderDelay(double distanceMetres,double temperatureK);
class SoundSynth {
public:
    static constexpr unsigned sampleRate=48000,channels=2;
    explicit SoundSynth(std::uint64_t seed=42);
    void setScene(const SoundScene& scene);
    void render(std::span<std::int16_t> interleavedStereo);
    std::uint64_t thunderCount() const { return thunderCount_; }
    std::size_t activeThunder() const;
private:
    struct Resonator {
        double low=0,band=0;
        double filter(double input,double frequency,double damping);
    };
    struct Channel {
        double windLow=0,windHigh=0,rainLow=0,rainHigh=0,waterBody=0,waterMid=0,foam=0,under=0,cave=0,dc=0;
        double windGain=.7071,shoreGain=.7071,streamGain=.7071;
        Resonator ripple;
    };
    struct Cycle {
        double age=0,period=0,strength=0;
        std::uint32_t rng=1;
        double advance(double seconds,double typicalPeriod);
    };
    struct Bubble {
        double last=0,older=0,feedback=0,decaySquared=0,pan=0;
        unsigned remaining=0;
    };
    struct Ambience {
        Cycle gust,lap,breaker;
        Resonator lowHowl,highHowl;
        std::array<Bubble,6> bubbles{};
        std::uint32_t bubbleRng=1,excitationRng=1;
        double nextBubble=0,gustLevel=0,howlLevel=0,howlFrequency=0,highFrequency=0;
        double lapFront=0,lapWash=0,freshwaterWash=0,rippleFrequency=0,crest=0,impact=0,backwash=0;
    };
    struct Voice { bool active=false;std::uint64_t delay=0,age=0,duration=0;double amplitude=0,pan=0,cutoff=0,low=0,rumble=0;std::uint32_t rng=1;Vec3 source{}; };
    void reset(std::uint64_t seed);
    static double noise(std::uint32_t& state);
    static constexpr unsigned controlFrames=128;
    void updateAmbience();
    std::array<double,2> renderBubbles();
    Ambience ambience_;
    SoundScene scene_;
    std::array<Channel,2> filters_{};
    std::array<Voice,8> voices_{};
    std::array<std::uint64_t,32> seen_{};
    std::size_t nextSeen_=0,seenCount_=0;
    std::array<std::uint32_t,2> rng_{};
    double volume_=0,wind_=0,rain_=0,water_=0,rustle_=0,under_=0,shelter_=0;
    double stream_=0,coastalLapping_=0,freshwaterLapping_=0,breakers_=0;
    std::uint64_t samples_=0,thunderCount_=0;
    bool initialized_=false;
};
void writeWave(const std::filesystem::path& path,std::span<const std::int16_t> stereo);
} // namespace planet
