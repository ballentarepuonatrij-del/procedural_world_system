#include "planet/water_motion.hpp"
#include "planet/hydrology.hpp"
#include "planet/rivers.hpp"
#include <complex>
#include <stdexcept>

namespace planet {
Wind2 windStress(Wind2 wind,Wind2 current) {
    const double x=wind.east-current.east,z=wind.north-current.north,speed=std::hypot(x,z);
    if(!std::isfinite(speed) || speed>100) throw std::invalid_argument("Invalid surface wind");
    const double drag=clamp((1.1+0.035*speed)*0.001,0.0011,0.003);
    return {1.225*drag*speed*x,1.225*drag*speed*z};
}
double waveFrequency(double k,double depth,double gravity) {
    if(!std::isfinite(k) || k<=0 || !std::isfinite(depth) || depth<=0 || !std::isfinite(gravity) || gravity<=0)
        throw std::invalid_argument("Invalid wave dispersion parameters");
    return std::sqrt(gravity*k*std::tanh(k*depth));
}
Wind2 advanceSlab(Wind2 u,Wind2 stress,double depth,double f,double drag,double seconds) {
    if(!std::isfinite(u.east) || !std::isfinite(u.north) || !std::isfinite(stress.east) || !std::isfinite(stress.north) ||
       !std::isfinite(depth) || depth<=0 || !std::isfinite(f) || !std::isfinite(drag) || drag<0 ||
       !std::isfinite(seconds) || seconds<0 || seconds>120) throw std::invalid_argument("Invalid ocean slab state");
    // Exact solution of du/dt = stress/(rho H) - (drag + i f) u.
    const std::complex<double> rate{drag,f},old{u.east,u.north},force{stress.east/(1025*depth),stress.north/(1025*depth)};
    const auto decay=std::exp(-rate*seconds);
    const auto next=std::abs(rate)<1e-12 ? old+force*seconds : old*decay+force*(1.0-decay)/rate;
    return {next.real(),next.imag()};
}
double waterPressure(double air,double depth,bool ocean,double gravity) {
    if(!std::isfinite(air) || air<0 || !std::isfinite(depth) || depth<0 || !std::isfinite(gravity) || gravity<=0)
        throw std::invalid_argument("Invalid hydrostatic pressure parameters");
    return air+(ocean ? 1025 : 1000)*gravity*depth;
}
WaterMotion::WaterMotion(const World& world,Vec3 observer) : config_(world.config()),anchor_(normalized(observer)),east_(east(anchor_)),north_(north(anchor_)) {}
void WaterMotion::setWindExperiment(std::optional<double> speed) {
    if(speed && (!std::isfinite(*speed) || *speed<0 || *speed>40)) throw std::invalid_argument("Water wind experiment must be in [0,40] m/s");
    experiment_=speed;
}
Vec3 WaterMotion::windAt(const Weather& weather,Vec3 p) const {
    if(!enabled_ || !weather.windEnabled()) return {};
    if(experiment_) return east(p)*(*experiment_);
    // The atmospheric model has one elevated layer. This prescribed reduction
    // is a surface-wind approximation, not a resolved boundary-layer profile.
    return weather.sample(p).velocity*0.7;
}
namespace {
struct SinCos {double sine,cosine;};
SinCos waveSinCos(double angle) {
    // Sample many neighbouring wave phases per frame. Reduce to a short
    // arc, then rotate the tabulated unit vector through the residual angle.
    // At 512 samples the residual is below 0.0123 rad even for negative phases.
    constexpr unsigned size=512;
    static const auto circle=[] {
        std::array<SinCos,size> table{};
        for(unsigned i=0;i<size;++i) {
            const double a=tau*i/size;table[i]={std::sin(a),std::cos(a)};
        }
        return table;
    }();
    if(!(std::abs(angle)<1e7)) return {std::sin(angle),std::cos(angle)};
    const double bin=angle*(size/tau);
    const int whole=static_cast<int>(bin);
    const auto& base=circle[static_cast<unsigned>(whole)&(size-1)];
    const double arc=(bin-whole)*(tau/size),arc2=arc*arc;
    const double s=arc*(1+arc2*(-1./6+arc2/120)),c=1+arc2*(-.5+arc2/24);
    return {base.sine*c+base.cosine*s,base.cosine*c-base.sine*s};
}
unsigned fetchGeometry(const World& world) {
    unsigned geometry=0;
    for(auto module:{Module::Ocean,Module::Terrain,Module::Landforms,Module::InlandWaters})
        geometry=2*geometry+static_cast<unsigned>(world.modules().enabled(module));
    return geometry;
}
}
void WaterMotion::surveyFetch(const World& world) {
    fetchGeometry_=fetchGeometry(world);fetch_.fill(0);
    if(!world.modules().enabled(Module::Ocean)) return;
    const auto terrain=world.relief(anchor_);
    if(terrain.inland || terrain.elevation>config_.seaLevel+350) return;
    const bool wet=terrain.elevation<config_.seaLevel;
    const double limit=std::min(480000.,config_.radius*.45);
    bool marine=wet;
    const auto trace=[&](double angle) {
        const auto axis=-(east_*std::cos(angle)+north_*std::sin(angle));
        const auto seaAt=[&](double distance) {
            const double arc=distance/config_.radius;
            const auto bed=world.relief(anchor_*std::cos(arc)+axis*std::sin(arc));
            return !bed.inland && bed.elevation<config_.seaLevel;
        };
        double start=0;
        if(!wet) {
            // Rays towards the neighbouring water start at that shore. A
            // single nearest point can select the back of a spit for every direction.
            for(double r:{16.,32.,64.,100.,160.,250.,400.,650.,1000.,1800.})
                if(r<limit && seaAt(r)) {start=r;marine=true;break;}
            if(start==0) return 1.;
        }
        double last=0;
        for(double r=24;;r*=1.45) {
            const double next=std::min(r,limit);
            if(!seaAt(start+next)) {
                double lo=last,hi=next;
                for(int j=0;j<4;++j) {const double mid=(lo+hi)*.5;if(seaAt(start+mid)) lo=mid;else hi=mid;}
                return std::max(1.,(lo+hi)*.5);
            }
            if(next>=limit) return limit;
            last=next;
        }
    };
    for(std::size_t d=0;d<directions;++d) {
        const double angle=tau*static_cast<double>(d)/directions;
        const double halfSector=tau/(3*directions);
        const double center=trace(angle),left=trace(angle-halfSector),right=trace(angle+halfSector);
        fetch_[d]=(.5*center+.25*left+.25*right);
    }
    if(!marine) fetch_.fill(0);
}
void WaterMotion::initializeBands(double depth) {
    const bool sea=fetch_[0]>0;
    for(std::size_t d=0;d<directions;++d) for(std::size_t b=0;b<waveBands.size();++b) {
        const auto i=d*waveBands.size()+b;
        const auto id=config_.seed+8917+d*3+b+(b>=3 ? 91117 : 0);
        const double angle=tau*static_cast<double>(d)/directions+.30*(randomUnit(id+7811)-.5);
        const double k=tau/waveBands[b];
        waves_[i]={east_*std::cos(angle)+north_*std::sin(angle),k,
            waveFrequency(k,sea ? 1000. : std::max(5.,depth),config_.gravity),tau*randomUnit(id),0};
    }
}
std::array<double,WaterMotion::count> WaterMotion::targets(Vec3 wind) const {
    std::array<double,count> result{};
    const double speed=length(wind);
    if(speed<.1) return result;
    const bool sea=fetch_[0]>0;
    const auto windDir=wind/speed;
    std::array<double,directions> alignment{},swellSpread{};
    std::size_t swellDir=0;double best=-1,windSum=0,swellSum=0;
    for(std::size_t d=0;d<directions;++d) {
        const double angle=tau*static_cast<double>(d)/directions;
        const auto axis=east_*std::cos(angle)+north_*std::sin(angle);
        const double cosine=std::max(0.,dot(axis,windDir));
        alignment[d]=std::pow(cosine,6);windSum+=alignment[d];
        const double exposure=fetch_[d]*(.55+.45*cosine);
        if(exposure>best) {best=exposure;swellDir=d;}
    }
    // A developed storm also sends long swell into exposed shores with a
    // locally offshore wind. Land cuts off both wind sea and incoming swell.
    const double swell=sea ? .24*smoothstep(9.,28.,speed) : 0;
    for(std::size_t d=0;d<directions;++d) {
        const double angle=tau*(static_cast<double>(d)-static_cast<double>(swellDir))/directions;
        swellSpread[d]=std::pow(std::max(0.,std::cos(angle)),6);swellSum+=swellSpread[d];
    }
    for(std::size_t d=0;d<directions;++d) {
        const double share=mix(alignment[d]/windSum,swellSpread[d]/swellSum,swell);
        if(share<1e-10) continue;
        const double fetchStar=config_.gravity*(sea ? fetch_[d] : 40.)/(speed*speed);
        const double hs=std::min(22.,.283*speed*speed/config_.gravity*std::tanh(.0125*std::pow(fetchStar,.42)));
        const double period=7.54*speed/config_.gravity*std::tanh(.077*std::pow(fetchStar,.25));
        const double peak=std::max(1.,config_.gravity*period*period/tau);
        std::array<double,waveBands.size()> chop{};
        const double chopPeak=clamp(.19*peak,8.,58.);
        const double chopShare=sea ? .065*smoothstep(22.,110.,peak)*std::min(1.,std::pow(12./std::max(hs,1.),2)) : 0;
        double total=0,chopTotal=0;
        for(std::size_t b=0;b<waveBands.size();++b) {
            auto& variance=result[d*waveBands.size()+b];
            const double ratio=waveBands[b]/peak,offset=std::log(ratio)/.65;
            variance=std::exp(-.5*offset*offset);
            if(sea && ratio<1.) variance=std::max(variance,.75*ratio*ratio);
            const double shortOffset=std::log(waveBands[b]/chopPeak)/.58;
            chop[b]=std::exp(-.5*shortOffset*shortOffset);
            total+=variance;chopTotal+=chop[b];
        }
        const double energy=share*hs*hs/16;
        for(std::size_t b=0;b<waveBands.size();++b) {
            auto& variance=result[d*waveBands.size()+b];
            variance=energy*mix(variance/total,chop[b]/chopTotal,chopShare);
        }
    }
    return result;
}
void WaterMotion::synchronize(const World& world,const Weather& weather,Vec3 observer) {
    if(world.config().seed!=config_.seed) throw std::invalid_argument("Reset water motion after changing the planet");
    enabled_=world.modules().enabled(Module::WaterMotion);
    globalFlow_=enabled_ && world.modules().enabled(Module::Ocean) && world.modules().enabled(Module::Wind) && !experiment_;
    if(globalFlow_) circulation_=world.waterNetwork();
    observer=normalized(observer);
    const double travel=length(observer-anchor_)*config_.radius;
    const double depth=config_.seaLevel-world.elevation(observer);
    // Refresh on approach to the coast, including a walk from an inland domain.
    if(!initialized_ || travel>5000 || fetchGeometry(world)!=fetchGeometry_ || (fetch_[0]==0 && depth>-30 && travel>600)) {
        const bool continuous=initialized_ && travel<16000;
        const auto oldAnchor=anchor_;const auto previous=waves_;
        anchor_=observer;east_=east(anchor_);north_=north(anchor_);
        surveyFetch(world);
        initializeBands(depth);
        mixedDepth_=clamp(depth,1.,15.);
        if(continuous) {
            for(std::size_t i=0;i<count;++i) {
                auto& w=waves_[i];const auto& old=previous[i];
                w.phase=std::remainder(old.phase+old.k*dot((observer-oldAnchor)*config_.radius,old.direction)+(w.omega-old.omega)*time_,tau);
                w.variance=old.variance;
            }
        } else {
            current_={};
            const auto spectrum=targets(windAt(weather,anchor_));
            for(std::size_t i=0;i<count;++i) waves_[i].variance=spectrum[i];
        }
        initialized_=true;prepareSurface();
    }
    oceanHere_=fetch_[0]>0 && depth>-30;
    wind_=windAt(weather,observer);
    if(probes_.empty()) probes_.resize(160);
    for(std::size_t i=0;i<probes_.size();++i) if(length(probes_[i]-observer)*config_.radius>250) {
        const auto id=hash64(config_.seed+77291+i);
        const double angle=tau*randomUnit(id),distance=200*std::sqrt(randomUnit(id+1));
        probes_[i]=normalized(observer+(east(observer)*std::cos(angle)+north(observer)*std::sin(angle))*(distance/config_.radius));
    }
}
void WaterMotion::advanceClock(double seconds) {
    if(!std::isfinite(seconds) || seconds<0 || seconds>86400) throw std::invalid_argument("Invalid wave clock step");
    if(enabled_ && seconds>0) {time_+=seconds;prepareSurface();}
}
void WaterMotion::step(const World& world,const Weather& weather,double seconds) {
    if(!std::isfinite(seconds) || seconds<0 || seconds>120) throw std::invalid_argument("Invalid water motion step");
    if(!enabled_) return;
    wind_=windAt(weather,anchor_);
    const Wind2 wind{dot(wind_,east_),dot(wind_,north_)};
    const auto stress=windStress(wind,current_);
    const double f=2*tau/config_.day*std::sin(latitude(anchor_));
    if(oceanHere_) current_=advanceSlab(current_,stress,mixedDepth_,f,1.0/14400+0.0025*std::hypot(current_.east,current_.north)/mixedDepth_,seconds);
    for(auto& p:probes_) p=normalized(p+current(p)*(seconds/config_.radius));
    const auto spectrum=targets(wind_);
    for(std::size_t i=0;i<waves_.size();++i) {
        auto& energy=waves_[i].variance;
        const double longBand=smoothstep(12.,300.,waveBands[i%waveBands.size()]);
        const double adjustment=spectrum[i]>energy ? mix(65.,240.,longBand) : mix(360.,1020.,longBand);
        const double rate=-std::expm1(-seconds/adjustment);
        energy=mix(energy,spectrum[i],rate);
    }
    prepareSurface();
    (void)world;
}
void WaterMotion::prepareSurface() {
    double variance=0,frequencyMoment=0,waveNumberMoment=0;
    for(const auto& w:waves_) {
        variance+=w.variance;frequencyMoment+=w.omega*w.variance;waveNumberMoment+=w.k*w.variance;
    }
    meanPeriod_=frequencyMoment>0 ? tau*variance/frequencyMoment : 0;
    orbitalK_=variance>0 ? waveNumberMoment/variance : 0;
    height_=4*std::sqrt(variance);amplitudeBound_=0;double inlandBound=0;
    for(auto& band:surface_) band.size=0;
    for(std::size_t i=0;i<count;++i) {
        const auto& w=waves_[i];if(w.variance<=std::max(1e-18,variance*1e-8)) continue;
        const double a=std::sqrt(2*w.variance);
        const double harmonic=std::min(.15,.5*w.k*a);
        auto& band=surface_[i%waveBands.size()];
        band.terms[band.size++]={w.direction*w.k,std::remainder(w.phase-w.omega*time_,tau),a,harmonic,w.omega};
        amplitudeBound_+=a*(1+harmonic);
        if(w.k>.2) inlandBound+=a;
    }
    inlandScale_=inlandBound>0 ? std::min(.2,.14/inlandBound) : 0;
}
WaveSurface WaterMotion::waves(Vec3 up,double depth,bool ocean,double minimumWavelength) const {
    if(!enabled_ || !initialized_ || depth<=0 || height_==0 || minimumWavelength>=waveBands.back()) return {};
    WaveSurface result;const Vec3 point=(up-anchor_)*config_.radius;
    for(std::size_t b=0;b<waveBands.size();++b) {
        const double wavelength=waveBands[b];
        if(wavelength<=minimumWavelength || (!ocean && tau/wavelength<=.2)) continue;
        const double resolved=minimumWavelength>0 && wavelength<2*minimumWavelength ? smoothstep(minimumWavelength,2*minimumWavelength,wavelength) : 1;
        const double factor=resolved*(ocean ? 1. : inlandScale_);
        const auto& band=surface_[b];
        for(std::size_t j=0;j<band.size;++j) {
            const auto& w=band.terms[j];const double angle=dot(point,w.waveVector)+w.phase;
            const auto [s,c]=waveSinCos(angle);const double a=w.amplitude*factor;
            // Bound second harmonic sharpens crests and broadens troughs; its spatial mean is zero.
            const double h=ocean ? w.harmonic*resolved : 0;
            result.height+=a*(c+h*(2*c*c-1));
            const double slope=a*s*(1+4*h*c);
            result.gradient+=w.waveVector*(-slope);
            result.verticalSpeed+=w.omega*slope;
        }
    }
    const double limit=depthLimit(depth),excess=std::abs(result.height)-.60*limit;
    if(excess>0) {
        // Depth-limited breaking affects only the largest individual crests and troughs.
        const double shoulder=.40*limit,remaining=shoulder/(shoulder+excess);
        result.height=std::copysign(limit-shoulder*remaining,result.height);
        result.gradient=result.gradient*(remaining*remaining);result.verticalSpeed*=remaining*remaining;
    }
    if(ocean && height_>.65 && result.height>0) {
        const double crest=result.height/std::min(height_,.70*depth);
        const double breaking=std::max(smoothstep(.12,.43,crest),.85*smoothstep(.15,.31,result.height/depth));
        result.whitecap=smoothstep(.65,5.,height_)*breaking*(1-smoothstep(100.,300.,minimumWavelength));
    }
    return result;
}
ShoreWaves WaterMotion::shoreWaves() const {
    ShoreWaves shore{};
    if(!enabled_ || !initialized_) return shore;
    shore.origin=anchor_;shore.east=east_;shore.north=north_;shore.radius=config_.radius;
    double total=0;
    for(std::size_t i=0;i<waves_.size();++i) {
        shore.bands[i%waveBands.size()].weight+=waves_[i].variance;
        total+=waves_[i].variance;
    }
    if(total<=0) return shore;
    shore.height=4*std::sqrt(total);
    for(std::size_t i=0;i<shore.bands.size();++i) {
        auto& b=shore.bands[i];const auto& wave=waves_[i];
        b.weight/=total;
        b.phase=std::remainder(wave.omega*time_+wave.phase,tau);
        b.previousCos=std::cos(.72*wave.omega);b.previousSin=std::sin(.72*wave.omega);
    }
    return shore;
}
SwashSample ShoreWaves::sample(Vec3 up,double depth,bool ocean,double distance,double open,double spacing,double sill) const {
    const double runout=ocean ? mix(18.,reach,smoothstep(2.,12.,height)) : 18.;
    if(height<=0 || open<=0 || distance>=runout || spacing>=28) return {};
    const double excursion=amplitude(height,ocean);
    const double blend=(1-smoothstep(.20+excursion,1.0+2*excursion,depth))*
        (1-smoothstep(runout*.55,runout,distance))*(1-smoothstep(8.,28.,spacing));
    if(blend<=0) return {};
    const auto offset=(up-origin)*radius;
    const double x=dot(offset,east),z=dot(offset,north);
    // Phase leads in deeper water. Adjacent parts of the front arrive at
    // slightly different times, in coordinates independent of the render mesh.
    const double along=.031*x+.046*z+.65*std::sin(.13*x-.09*z);
    const double phase=along+.95*clamp(depth,-maxRise(ocean),2.);
    double level=0,previous=0,velocity=0;
    for(std::size_t i=0;i<bands.size();++i) {
        const auto& b=bands[i];if(b.weight<.0001) continue;
        const double angle=b.phase+phase/(1.+.65*static_cast<double>(i));
        const auto [s,c]=waveSinCos(angle);
        level+=b.weight*s;velocity+=b.weight*c;
        previous+=b.weight*(s*b.previousCos-c*b.previousSin);
    }
    const double a=excursion*open;
    const double foam=blend*open*(ocean ? 1. : .32)*smoothstep(.008,.20,height)*(.35+.65*smoothstep(-.55,.65,velocity));
    double rise=a*level,lastRise=a*std::max(level,previous-.10);
    // A hollow behind a beach ridge can only fill once the crest clears the saddle.
    if(depth<=0 && sill>-depth+.001) {
        rise*=smoothstep(sill,sill+.025,rise);
        lastRise*=smoothstep(sill,sill+.025,lastRise);
    }
    return {rise,lastRise,blend,foam};
}
Vec3 WaterMotion::current(Vec3 p,double belowSurface) const {
    if(!enabled_ || !oceanHere_) return {};
    auto flow=(east_*current_.east+north_*current_.north)*std::exp(-std::max(0.0,belowSurface-mixedDepth_)/mixedDepth_);
    if(globalFlow_ && circulation_) flow+=circulation_->oceanCurrent(p,belowSurface);
    return flow-p*dot(flow,p);
}
LiquidSample liquidAt(const World& world,const Hydrology* water,const WaterMotion* motion,Vec3 p) {
    p=normalized(p);const auto terrain=world.relief(p);LiquidSample liquid; liquid.bed=water ? water->ground(world,p,terrain.elevation) : terrain.elevation;
    if(const auto cave=world.caveSite(p);cave && cave->coastal) {
        const auto column=cave->column(p);if(column.valid()) liquid.bed=std::min(liquid.bed,column.floor);
    }
    liquid.level=liquid.bed;
    const auto river=world.modules().enabled(Module::Rivers) ? world.waterNetwork()->sample(p) : RiverSample{};
    if(terrain.inland && terrain.waterLevel>liquid.bed+.0005) {
        liquid.present=true;liquid.level=terrain.waterLevel;
    } else if(river.wet && river.level>world.config().seaLevel+.02) {
        liquid.present=true;liquid.river=true;liquid.level=river.level;
        if(world.modules().enabled(Module::WaterMotion)) liquid.current=river.downstream*river.speed;
    } else if(world.modules().enabled(Module::Ocean) && liquid.bed<world.config().seaLevel) {
        liquid.ocean=true; liquid.present=true; liquid.level=world.config().seaLevel;
        if(motion) liquid.current=motion->current(p);
    } else if(water) {
        const auto ground=water->sample(p);
        if(ground.available && (ground.depth+ground.frozenDepth)*ground.weight>0.0005) {
            liquid.present=true; liquid.level=liquid.bed+(ground.depth+ground.frozenDepth)*ground.weight;
            liquid.current=water->flowVector(ground.velocity); liquid.sediment=ground.sedimentKgM3;
        }
    }
    if(liquid.present) {
        const double depth=std::max(0.,liquid.level-liquid.bed);
        if(water) liquid.ice=water->iceAt(p,depth,liquid.level,liquid.ocean,liquid.river ? river.speed : 0);
        const auto wave=motion && !liquid.river ? motion->waves(p,depth,liquid.ocean) : WaveSurface{};
        const double displacement=wave.height*liquid.ice.waveFactor();
        liquid.surfaceVerticalSpeed=wave.verticalSpeed*liquid.ice.waveFactor();
        liquid.orbitalWaveNumber=motion ? motion->orbitalWaveNumber() : 0;
        liquid.surfaceLevel=liquid.level+displacement+liquid.ice.freeboard;
        liquid.level+=displacement-liquid.ice.submerged*liquid.ice.cover;
        liquid.current=liquid.current*(1-.85*liquid.ice.cover);
    }
    liquid.depth=std::max(0.0,liquid.level-liquid.bed);
    return liquid;
}
} // namespace planet
