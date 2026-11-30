#include "planet/sound.hpp"
#include <fstream>
#include <stdexcept>

namespace planet {
double speedOfSound(double t) {
    if(!std::isfinite(t) || t<150 || t>370) throw std::invalid_argument("Acoustic temperature must be 150..370 K");
    return std::sqrt(1.4*gasConstantAir*t);
}
double thunderDelay(double distance,double t) {
    if(!std::isfinite(distance) || distance<0) throw std::invalid_argument("Invalid acoustic distance");
    return distance/speedOfSound(t);
}
SoundSynth::SoundSynth(std::uint64_t seed) {reset(seed);}
void SoundSynth::reset(std::uint64_t seed) {
    scene_={};scene_.seed=seed;filters_={};voices_={};seen_={};nextSeen_=seenCount_=0;
    rng_={static_cast<std::uint32_t>(hash64(seed+91237))|1U,static_cast<std::uint32_t>(hash64(seed+15279))|1U};
    const auto state=[&](unsigned salt) { return static_cast<std::uint32_t>(hash64(seed+salt))|1U; };
    ambience_={};
    ambience_.gust.rng=state(3107);ambience_.lap.rng=state(7611);ambience_.breaker.rng=state(11791);
    ambience_.bubbleRng=state(5303);ambience_.excitationRng=state(9509);
    volume_=wind_=rain_=water_=rustle_=under_=shelter_=stream_=coastalLapping_=freshwaterLapping_=breakers_=0;
    samples_=0;thunderCount_=0;initialized_=false;
}
double SoundSynth::noise(std::uint32_t& state) {
    state^=state<<13;state^=state>>17;state^=state<<5;
    return static_cast<double>(state)/2147483648.0-1;
}
void SoundSynth::setScene(const SoundScene& scene) {
    for(double x:{scene.volume,scene.wind,scene.rain,scene.water,scene.rustle,scene.stream,scene.streamSize,
                  scene.lapping,scene.freshwaterLapShare,scene.breakers})
        if(!std::isfinite(x) || x<0 || x>1) throw std::invalid_argument("Acoustic levels must be 0..1");
    for(double x:{scene.windPan,scene.waterPan,scene.streamPan}) if(!std::isfinite(x) || std::abs(x)>1) throw std::invalid_argument("Invalid acoustic pan");
    if(!std::isfinite(length(scene.listener)) || !std::isfinite(length(scene.right)) || std::abs(length(scene.right)-1)>1e-6 || scene.strikes.size()>16)
        throw std::invalid_argument("Invalid acoustic scene");
    if(!std::isfinite(scene.wavePeriod) || scene.wavePeriod<1 || scene.wavePeriod>16)
        throw std::invalid_argument("Acoustic wave period must be 1..16 seconds");
    (void)speedOfSound(scene.temperature);
    for(const auto& s:scene.strikes) if(!std::isfinite(s.distance) || s.distance<0 || s.distance>20000 || !std::isfinite(s.age) || s.age<0 ||
       !std::isfinite(s.pan) || std::abs(s.pan)>1 || !std::isfinite(s.strength) || s.strength<0 || s.strength>2 || !std::isfinite(length(s.source)))
        throw std::invalid_argument("Invalid thunder event");
    if(scene.seed!=scene_.seed) reset(scene.seed);
    if(!scene.audible || !scene.thunderEnabled || (initialized_ && length(scene.listener-scene_.listener)>1000)) for(auto& voice:voices_) voice.active=false;
    scene_=scene;initialized_=true;
    for(auto& v:voices_) if(v.active && length(v.source)>0)
        v.pan=clamp(dot(normalized(v.source-scene.listener),scene.right),-1.0,1.0);
    for(const auto& strike:scene.strikes) {
        const auto end=seen_.begin()+static_cast<std::ptrdiff_t>(seenCount_);
        if(std::find(seen_.begin(),end,strike.key)!=end) continue;
        seen_[nextSeen_++%seen_.size()]=strike.key;seenCount_=std::min(seen_.size(),seenCount_+1);
        const double delay=thunderDelay(strike.distance,scene.temperature)-strike.age;
        // Ignore sounds whose arrival was skipped by a teleport or a fast clock.
        if(!scene.audible || !scene.thunderEnabled || delay<-.1 || strike.strength==0) continue;
        auto slot=std::find_if(voices_.begin(),voices_.end(),[](const Voice& v){return !v.active;});
        if(slot==voices_.end()) continue;
        *slot={true,static_cast<std::uint64_t>(std::max(0.0,delay)*sampleRate),0,
            static_cast<std::uint64_t>((4+strike.distance/4000)*sampleRate),
            .7*strike.strength*600/(400+strike.distance),strike.pan,
            1-std::exp(-tau*(200+4000*std::exp(-strike.distance/5000))/sampleRate),0,0,
            static_cast<std::uint32_t>(hash64(strike.key+183))|1U,strike.source};
        ++thunderCount_;
    }
}
std::size_t SoundSynth::activeThunder() const {return static_cast<std::size_t>(std::count_if(voices_.begin(),voices_.end(),[](const Voice& v){return v.active;}));}
double SoundSynth::Resonator::filter(double input,double frequency,double damping) {
    low+=frequency*band;
    band+=frequency*(input-low-damping*band);
    return band;
}
double SoundSynth::Cycle::advance(double seconds,double typicalPeriod) {
    if(age>=period) {
        age-=period;
        period=typicalPeriod*(1+.36*noise(rng));
        strength=.77+.23*noise(rng);
    }
    const double phase=age/period;
    age+=seconds;
    return phase;
}
void SoundSynth::updateAmbience() {
    constexpr double dt=static_cast<double>(controlFrames)/sampleRate;
    auto& a=ambience_;
    const double gust=a.gust.advance(dt,6.7-2.7*wind_);
    a.gustLevel=a.gust.strength*smoothstep(.015,.36,gust)*(1-smoothstep(.38,.94,gust));
    const double pitch=118+235*wind_+113*a.gustLevel+16*std::sin(tau*gust);
    a.howlFrequency=2*std::sin(pi*pitch/sampleRate);
    a.highFrequency=2*std::sin(pi*pitch*(1.51+.19*a.gust.strength)/sampleRate);
    a.howlLevel=smoothstep(.13,.55,wind_)*(.14+.86*a.gustLevel);

    const double lapPeriod=clamp(scene_.wavePeriod*.46,.8,2.4)*(1+.85*scene_.freshwaterLapShare);
    const double lap=a.lap.advance(dt,lapPeriod);
    a.lapFront=a.lap.strength*smoothstep(.035,.095,lap)*(1-smoothstep(.11,.24,lap));
    a.lapWash=a.lap.strength*smoothstep(.08,.23,lap)*(1-smoothstep(.25,.69,lap));
    a.freshwaterWash=a.lap.strength*smoothstep(.05,.25,lap)*(1-smoothstep(.31,.71,lap));
    a.rippleFrequency=2*std::sin(pi*(350+300*a.lap.strength+280*a.lapFront)/sampleRate);
    const double wave=a.breaker.advance(dt,std::max(2.3,scene_.wavePeriod));
    a.crest=a.breaker.strength*smoothstep(.015,.27,wave)*(1-smoothstep(.31,.53,wave));
    a.impact=a.breaker.strength*smoothstep(.255,.283,wave)*(1-smoothstep(.30,.42,wave));
    a.backwash=a.breaker.strength*smoothstep(.27,.40,wave)*(1-smoothstep(.44,.94,wave));

    // Short damped resonances overlap in a brook. Wider channels favour lower,
    // less prominent bubbles over a stronger continuous rush.
    a.nextBubble-=dt;
    if(a.nextBubble>0 || stream_<.004) return;
    const double size=scene_.streamSize;
    a.nextBubble=(1+.63*noise(a.bubbleRng))/(17+16*stream_);
    auto slot=std::find_if(a.bubbles.begin(),a.bubbles.end(),[](const Bubble& b){return b.remaining==0;});
    if(slot==a.bubbles.end()) return;
    const double hz=(1100+770*noise(a.bubbleRng))*(1-.43*size);
    const double angle=tau*hz/sampleRate;
    const double decaySeconds=(.012+.006*noise(a.bubbleRng))*std::sqrt(1000/hz);
    const double decay=std::exp(-1/(decaySeconds*sampleRate));
    const double amplitude=(.16+.085*noise(a.bubbleRng))*(1-.52*size);
    *slot={amplitude*std::sin(angle),0,2*decay*std::cos(angle),decay*decay,.35*noise(a.bubbleRng),
           static_cast<unsigned>(6*decaySeconds*sampleRate)};
}
std::array<double,2> SoundSynth::renderBubbles() {
    std::array<double,2> water{};
    for(auto& b:ambience_.bubbles) if(b.remaining) {
        water[0]+=b.last*(1-b.pan);water[1]+=b.last*(1+b.pan);
        const double next=b.feedback*b.last-b.decaySquared*b.older;
        b.older=b.last;b.last=next;--b.remaining;
    }
    return water;
}
void SoundSynth::render(std::span<std::int16_t> pcm) {
    if(pcm.size()%channels) throw std::invalid_argument("Audio buffer must contain stereo frames");
    constexpr double smooth=1.0/(sampleRate*.04),slow=1.0/(sampleRate*.12);
    const double target=scene_.audible ? scene_.volume : 0;
    const double freshwaterLap=scene_.lapping*scene_.freshwaterLapShare;
    const double coastalLap=scene_.lapping-freshwaterLap;
    const std::array<double,2> windPan{std::sqrt((1-scene_.windPan*.5)/2),std::sqrt((1+scene_.windPan*.5)/2)};
    const std::array<double,2> waterPan{std::sqrt((1-scene_.waterPan*.6)/2),std::sqrt((1+scene_.waterPan*.6)/2)};
    const std::array<double,2> streamPan{std::sqrt((1-scene_.streamPan*.78)/2),std::sqrt((1+scene_.streamPan*.78)/2)};
    for(std::size_t frame=0;frame<pcm.size()/channels;++frame) {
        volume_+=(target-volume_)*smooth;if(target==0 && volume_<1e-6) volume_=0;
        wind_+=(scene_.wind-wind_)*slow;rain_+=(scene_.rain-rain_)*slow;water_+=(scene_.water-water_)*slow;rustle_+=(scene_.rustle-rustle_)*slow;
        stream_+=(scene_.stream-stream_)*slow;breakers_+=(scene_.breakers-breakers_)*slow;
        coastalLapping_+=(coastalLap-coastalLapping_)*slow;
        freshwaterLapping_+=(freshwaterLap-freshwaterLapping_)*slow;
        under_+=(static_cast<double>(scene_.underwater)-under_)*smooth;shelter_+=(static_cast<double>(scene_.sheltered)-shelter_)*smooth;
        std::array<double,2> thunder{};
        for(auto& v:voices_) if(v.active) {
            if(v.delay) {--v.delay;continue;}
            const double t=static_cast<double>(v.age)/sampleRate;
            const double n=noise(v.rng);v.low+=(n-v.low)*v.cutoff;v.rumble+=(n-v.rumble)*.008;
            const double envelope=std::min(1.0,t/.012)*std::exp(-t/(1.0+static_cast<double>(v.duration)/sampleRate*.18));
            const double tail=clamp((static_cast<double>(v.duration-v.age)/sampleRate)/.25,0.0,1.0);
            const double sound=(v.low*std::exp(-t*7)*1.2+v.rumble*7)*envelope*tail*v.amplitude;
            thunder[0]+=sound*std::sqrt((1-v.pan)/2);thunder[1]+=sound*std::sqrt((1+v.pan)/2);
            if(++v.age>=v.duration) v.active=false;
        }
        if(samples_%controlFrames==0) updateAmbience();
        auto& a=ambience_;
        const double excitation=noise(a.excitationRng);
        const double howl=a.lowHowl.filter(excitation,a.howlFrequency,.058)
                         +.48*a.highHowl.filter(excitation,a.highFrequency,.082);
        const double gust=.42+1.05*a.gustLevel;
        const double commonWater=noise(a.excitationRng);
        const auto bubbles=renderBubbles();
        for(unsigned ch=0;ch<channels;++ch) {
            auto& f=filters_[ch];
            const double n=noise(rng_[ch]),rainNoise=noise(rng_[ch]),seaNoise=.76*noise(rng_[ch])+.43*commonWater;
            f.windGain+=(windPan[ch]-f.windGain)*smooth;
            f.shoreGain+=(waterPan[ch]-f.shoreGain)*smooth;
            f.streamGain+=(streamPan[ch]-f.streamGain)*smooth;
            f.windLow+=(n-f.windLow)*(.064+.11*a.gustLevel);f.windHigh+=(n-f.windHigh)*.012;
            f.rainLow+=(rainNoise-f.rainLow)*.55;f.rainHigh+=(rainNoise-f.rainHigh)*.055;
            f.waterBody+=(seaNoise-f.waterBody)*.017;f.waterMid+=(seaNoise-f.waterMid)*.14;f.foam+=(seaNoise-f.foam)*.43;
            const double mid=f.waterMid-f.waterBody,foam=f.foam-f.waterMid;
            const double ripple=f.ripple.filter(seaNoise,a.rippleFrequency,.24);
            const double wind=((.56*f.windLow+1.2*f.windHigh)*gust+.47*howl*a.howlLevel)*wind_*f.windGain;
            const double leaves=(n-f.windLow)*.065*rustle_*gust;
            const double rain=(f.rainLow-f.rainHigh)*.27*rain_;
            const double stream=(bubbles[ch]+(.53+.68*scene_.streamSize)*mid+.37*foam)*stream_*f.streamGain;
            const double seaLap=(.45*ripple*a.lapFront+(.63*mid+.28*foam)*a.lapWash)*coastalLapping_;
            const double pondLap=(.24*f.waterMid+.16*f.waterBody+.032*ripple)*a.freshwaterWash*freshwaterLapping_;
            const double surf=(1.35*f.waterBody*a.crest+(3.4*f.waterBody+.94*mid)*a.impact
                              +(.85*mid+.61*foam)*a.backwash)*breakers_;
            const double sea=(.62*f.waterBody+.37*mid)*water_;
            double sound=wind+leaves+rain+stream+(seaLap+pondLap+surf+sea)*f.shoreGain+thunder[ch];
            f.under+=(sound-f.under)*.035;f.cave+=(sound-f.cave)*.12;
            sound=mix(sound,f.under*.32,under_);sound=mix(sound,f.cave*.12,shelter_);
            f.dc+=(sound-f.dc)*.0007;sound=(sound-f.dc)*volume_;
            // Continuous soft limiting; PCM always remains strictly inside full scale.
            sound=.9*sound/(1+std::abs(sound));
            pcm[frame*channels+ch]=static_cast<std::int16_t>(std::lround(sound*32767));
        }
        ++samples_;
    }
}
void writeWave(const std::filesystem::path& path,std::span<const std::int16_t> pcm) {
    if(pcm.size()%2 || pcm.size()>SoundSynth::sampleRate*SoundSynth::channels*60)
        throw std::invalid_argument("WAV export requires stereo PCM of at most 60 seconds");
    std::ofstream out(path,std::ios::binary);if(!out) throw std::runtime_error("Cannot open WAV output");
    const auto word=[&](std::uint32_t value,unsigned bytes) {for(unsigned i=0;i<bytes;++i) out.put(static_cast<char>((value>>(8*i))&255U));};
    const auto size=static_cast<std::uint32_t>(pcm.size()*sizeof(std::int16_t));
    out.write("RIFF",4);word(36+size,4);out.write("WAVEfmt ",8);word(16,4);word(1,2);word(2,2);
    word(SoundSynth::sampleRate,4);word(SoundSynth::sampleRate*4,4);word(4,2);word(16,2);out.write("data",4);word(size,4);
    for(const auto value:pcm) word(static_cast<std::uint16_t>(value),2);
    out.flush();
    if(!out) throw std::runtime_error("Cannot write WAV output");
}
} // namespace planet
