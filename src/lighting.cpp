#include "planet/lighting.hpp"
#include <stdexcept>

namespace planet {
namespace {
Color blend(Color a,Color b,double t) {return {static_cast<float>(mix(a.r,b.r,t)),static_cast<float>(mix(a.g,b.g,t)),static_cast<float>(mix(a.b,b.b,t))};}
Color scale(Color a,double t) {return {static_cast<float>(a.r*t),static_cast<float>(a.g*t),static_cast<float>(a.b*t)};}
}
double siderealAngle(const Config& c,double seconds) {
    if(!std::isfinite(seconds) || !(c.day>0) || !(c.year>0)) throw std::invalid_argument("Invalid astronomical clock");
    return tau*(std::remainder(seconds,c.day)/c.day+std::remainder(seconds,c.year)/c.year);
}
Vec3 inertialToPlanet(Vec3 p,const Config& c,double seconds) {return rotate(normalized(p),{0,1,0},-siderealAngle(c,seconds));}
double relativeAirMass(double elevation) {
    if(!std::isfinite(elevation)) throw std::invalid_argument("Invalid solar elevation");
    const double h=clamp(degrees(elevation),0.0,90.0);
    return 1/(std::sin(radians(h))+.50572*std::pow(h+6.07995,-1.6364));
}
namespace {
double visibleDisc(double elevation,double horizon,double radius) {
    const double q=clamp((elevation-horizon)/radius,-1.,1.);
    return (std::asin(q)+q*std::sqrt(std::max(0.,1-q*q))+pi/2)/pi;
}
double luminance(Color c) {return .2126*c.r+.7152*c.g+.0722*c.b;}
double solarSkyLux(double degreesAboveHorizon) {
    if(degreesAboveHorizon>=0) return 400+14500*std::pow(std::sin(radians(std::min(90.,degreesAboveHorizon))),.72);
    // Approximate clear-sky horizontal illuminance for each three degrees of solar depression.
    constexpr std::array lux{400.,45.,3.4,.15,.009,.0007,.00004};
    const double depression=-degreesAboveHorizon/3;
    if(depression>=6) return lux.back()*std::exp(-2.5*(depression-6));
    const auto i=static_cast<std::size_t>(depression);
    return lux[i]*std::pow(lux[i+1]/lux[i],depression-static_cast<double>(i));
}
double beamCloudTransmission(double water,double elevation) {
    return std::exp(-7*water/std::max(.2,std::sin(std::max(0.,elevation))));
}
Color scattering(const Lighting& l,double h,double azimuthCosine) {
    const double vertical=std::sqrt(h);
    Color color=blend(l.horizonColor,l.zenith,vertical);
    const double mu=clamp(h*dot(l.sun,l.up)+std::sqrt(std::max(0.,1-h*h))*std::cos(l.elevation)*azimuthCosine,-1.,1.);
    // Rayleigh angular phase and a forward aerosol lobe (Henyey–Greenstein, g = 0.75).
    const double clear=1-l.cloudCover;
    color=scale(color,1+clear*l.daylight*.20*(mu*mu-.35));
    const double mie=.025/(std::pow(1.5625-1.5*mu,1.5)+.08)*l.direct*l.airDensity;
    const double belt=std::exp(-7*h)*l.twilight;
    const double west=std::pow(.5+.5*azimuthCosine,3);
    color=blend(color,{.90f,.37f,.13f},belt*west*(.82-.62*l.cloudCover));
    // The antisolar shadow rises with solar depression, with a pink scattering band above it.
    const double shadowHeight=std::sin(std::max(0.,-l.elevation));
    const double east=std::max(0.,-azimuthCosine);
    const double shadow=east*l.twilight*clear*(1-smoothstep(shadowHeight-.025,shadowHeight+.025,h));
    color=blend(color,{.032f,.050f,.095f},shadow*.75);
    const double ring=(h-shadowHeight-.055)/.065;
    color=blend(color,{.44f,.23f,.30f},.52*east*l.twilight*clear*std::exp(-ring*ring));
    return {static_cast<float>(color.r+mie*l.sunlight.r),static_cast<float>(color.g+mie*l.sunlight.g),static_cast<float>(color.b+mie*l.sunlight.b)};
}
double skyAzimuth(const Lighting& l,Vec3 v,double h) {
    return clamp(dot(v,l.solarTangent)/std::sqrt(std::max(1e-12,1-h*h)),-1.,1.);
}
Color moonHalo(const Lighting& l,Vec3 v,Color color) {
    if(l.moonLux<=.00001 || l.airDensity==0) return color;
    double angular=std::max(0.,dot(v,l.moon.direction));
    angular*=angular;angular*=angular;angular*=angular;angular*=angular;
    const double glow=angular*angular*.48*l.airDensity;
    return {static_cast<float>(color.r+glow*l.moonlight.r),static_cast<float>(color.g+glow*l.moonlight.g),static_cast<float>(color.b+glow*l.moonlight.b)};
}
}
Moon moonPosition(const Config& c,Vec3 observer,double altitude,double seconds) {
    // Idealized prograde orbit. Longitude is measured in the same ecliptic frame as the Sun.
    const double cycle=std::remainder(seconds,29.53059*c.day)/(29.53059*c.day);
    const double year=std::remainder(seconds,c.year)/c.year;
    const double lon=tau*(cycle+year)+radians(-77.1),node=radians(38);
    const Vec3 ecliptic=rotate(direction(0,lon),direction(0,node),radians(5.145));
    const auto geocentric=inertialToPlanet(rotate(ecliptic,{1,0,0},c.obliquity),c,seconds);
    const auto up=normalized(observer);
    const Vec3 relative=geocentric*60.3-up*(1+altitude/c.radius);
    Moon m;m.direction=normalized(relative);
    m.angularRadius=std::asin(clamp(.2727/length(relative),0.,1.));
    m.elevation=std::asin(clamp(dot(m.direction,up),-1.,1.));
    m.illuminated=clamp((1-dot(m.direction,orbit(c,seconds).sunDirection))*.5,0.,1.);
    return m;
}
Lighting lighting(const Config& c,Vec3 observer,double seconds,const SkyConditions& conditions) {
    if(!std::isfinite(length(observer)) || length(observer)<1e-9 || !std::isfinite(seconds) ||
       !std::isfinite(conditions.altitude) || !std::isfinite(conditions.cloudWater) || conditions.cloudWater<0 ||
       !std::isfinite(conditions.sunCloudWater) || conditions.sunCloudWater<0 || !std::isfinite(conditions.rainMmH) || conditions.rainMmH<0 ||
       (conditions.moonCloudWater && (!std::isfinite(*conditions.moonCloudWater) || *conditions.moonCloudWater<0)))
        throw std::invalid_argument("Invalid sky conditions");
    const auto sun=orbit(c,seconds);
    Lighting l;l.sun=sun.sunDirection;l.up=normalized(observer);
    const double sinSun=clamp(dot(l.up,l.sun),-1.,1.);
    l.elevation=std::asin(sinSun);const auto projected=l.sun-l.up*sinSun;
    l.solarTangent=length(projected)>1e-9 ? normalized(projected) : east(l.up);
    l.horizon=-std::acos(c.radius/(c.radius+std::max(0.0,conditions.altitude)));
    l.angularRadius=.00465047/sun.distanceAU;
    l.airDensity=conditions.atmosphere ? std::exp(-std::max(0.0,conditions.altitude)/8500) : 0;
    l.cloudCover=conditions.atmosphere ? 1-std::exp(-7*conditions.cloudWater) : 0;
    const double cloudTransmission=conditions.atmosphere ? beamCloudTransmission(conditions.sunCloudWater,l.elevation) : 1;
    const double air=relativeAirMass(l.elevation)*l.airDensity;
    const double solar=visibleDisc(l.elevation,l.horizon,l.angularRadius)*cloudTransmission*sun.irradiance/1361.;
    l.sunlight={static_cast<float>(solar*std::exp(-.065*air)),static_cast<float>(solar*std::exp(-.12*air)),static_cast<float>(solar*std::exp(-.26*air))};
    l.direct=luminance(l.sunlight);l.sunLux=125000*l.direct*std::max(0.,sinSun);
    l.moon=moonPosition(c,observer,conditions.altitude,seconds);
    const double moonAir=relativeAirMass(l.moon.elevation)*l.airDensity;
    l.moonTransmission=visibleDisc(l.moon.elevation,l.horizon,l.moon.angularRadius)*std::exp(-.13*moonAir);
    if(conditions.atmosphere) l.moonTransmission*=beamCloudTransmission(conditions.moonCloudWater.value_or(conditions.cloudWater),l.moon.elevation);
    const double alpha=std::acos(clamp(2*l.moon.illuminated-1.,-1.,1.));
    const double phase=std::max(0.,(std::sin(alpha)+(pi-alpha)*std::cos(alpha))/pi);
    const double moonBeam=.30*(sun.irradiance/1361.)*std::pow(phase,1.5)*l.moonTransmission;
    l.moonLux=moonBeam*std::max(0.,std::sin(l.moon.elevation));
    const double moonDisplay=.087*std::sqrt(moonBeam/.30);
    l.moonlight={static_cast<float>(moonDisplay),static_cast<float>(moonDisplay*.96*std::exp(-.012*moonAir)),static_cast<float>(moonDisplay*.91*std::exp(-.034*moonAir))};

    const double elevation=degrees(l.elevation-l.horizon);
    const double clear=1-l.cloudCover,clearStars=clear*clear;
    const double skySolar=solarSkyLux(elevation)*l.airDensity*sun.irradiance/1361.*(1-.55*l.cloudCover);
    l.starlightLux=.00025*clearStars;
    l.skyLux=skySolar+l.starlightLux+.00065*l.airDensity*(.15+.85*clearStars)+.10*l.moonLux*l.airDensity;
    l.daylight=clamp(std::pow(skySolar/14900.,.29),0.,1.);
    l.twilight=smoothstep(-15.,-4.,elevation)*(1-smoothstep(1.,13.,elevation))*l.airDensity;
    l.night=1-smoothstep(-18.,-3.,elevation);
    const double space=1-smoothstep(0.,.02,l.airDensity);
    l.starVisibility=mix(space,1.,l.night)*clearStars/(1+2.2*std::sqrt(l.moonLux)*l.airDensity);
    const double nightBase=(.24+.76*clearStars)*(1-l.daylight);
    const double moonSky=std::sqrt(l.moonLux/.30)*l.airDensity;
    const Color diffuse=blend({.33f,.40f,.54f},{.74f,.76f,.79f},l.cloudCover);
    // Long slant paths still illuminate the ground after the solar disc has set.
    const double afterglow=l.twilight*(.6+.4*clear);
    l.ambient={static_cast<float>(l.daylight*diffuse.r+.19*afterglow+.010*nightBase+.012*moonSky),
               static_cast<float>(l.daylight*diffuse.g+.154*afterglow+.013*nightBase+.014*moonSky),
               static_cast<float>(l.daylight*diffuse.b+.15*afterglow+.018*nightBase+.018*moonSky)};
    if(!conditions.atmosphere) l.ambient={.003f,.0035f,.004f};
    const double rain=1-.24*clamp(conditions.rainMmH/60.,0.,1.);
    const Color zenithDay=blend({.105f,.32f,.59f},{.34f,.38f,.43f},l.cloudCover);
    const Color horizonDay=blend({.68f,.78f,.85f},{.43f,.47f,.51f},l.cloudCover);
    const double glow=(.3+.7*clearStars)+2.0*moonSky;
    l.zenith=scale(blend(scale({.004f,.006f,.011f},glow),zenithDay,l.daylight),l.airDensity*rain);
    l.horizonColor=scale(blend(scale({.009f,.013f,.019f},glow),horizonDay,l.daylight),l.airDensity*rain);
    l.cloudColor=blend(scale({.006f,.008f,.012f},.7+3*moonSky),blend({.89f,.90f,.92f},{.40f,.42f,.45f},l.cloudCover),l.daylight);
    l.cloudColor=blend(l.cloudColor,{.62f,.31f,.20f},l.twilight*.28*clear);
    return l;
}
DirectLight mainLight(const Lighting& l) {
    if(luminance(l.moonlight)>l.direct) return {l.moon.direction,l.moonlight,true};
    return {l.sun,l.sunlight,false};
}
Color skyColor(const Lighting& l,Vec3 view) {
    view=normalized(view);const double h=clamp(dot(view,l.up),-1.,1.);
    return moonHalo(l,view,scattering(l,std::max(0.,h),skyAzimuth(l,view,h)));
}
void SkyTable::update(const Lighting& l) {
    const auto q=[](double x){return static_cast<int>(std::lround(x*256));};
    const std::array key{q(l.elevation),q(l.daylight),q(l.twilight),q(l.cloudCover),q(l.direct),q(l.airDensity),
        q(l.zenith.r),q(l.zenith.g),q(l.zenith.b),q(l.horizonColor.r),q(l.horizonColor.g),q(l.horizonColor.b),q(l.sunlight.b)};
    if(key_==key) return;
    for(int y=0;y<heights;++y) for(int x=0;x<azimuths;++x) {
        const double v=static_cast<double>(y)/(heights-1);
        const double h=v*v/(v*v+(1-v)*(1-v));
        colors_[y*azimuths+x]=scattering(l,h,2.*x/(azimuths-1)-1);
    }
    key_=key;
}
Color SkyTable::sample(const Lighting& l,Vec3 v) const {
    const double h=clamp(dot(v,l.up),-1.,1.);
    const double root=std::sqrt(std::max(0.,h));
    const double x=(.5+.5*skyAzimuth(l,v,h))*(azimuths-1),y=root/(root+std::sqrt(1-std::max(0.,h)))*(heights-1);
    const int ix=std::min(static_cast<int>(x),azimuths-2),iy=std::min(static_cast<int>(y),heights-2);
    const auto* row=colors_.data()+iy*azimuths+ix;
    return moonHalo(l,v,blend(blend(row[0],row[1],x-ix),blend(row[azimuths],row[azimuths+1],x-ix),y-iy));
}
double EyeAdaptation::update(double lux,double realSeconds) {
    if(!std::isfinite(lux) || lux<0 || !std::isfinite(realSeconds) || realSeconds<0) throw std::invalid_argument("Invalid eye adaptation");
    const double target=clamp(.23*std::log2(100./std::max(.0001,lux)),0.,2.45);
    if(!stops_) stops_=target;
    const double tauSeconds=target>*stops_ ? 8. : 1.1;
    *stops_+= (target-*stops_)*(-std::expm1(-realSeconds/tauSeconds));
    return gain();
}
Color exposedColor(Color c,double gain) {
    if(gain==1) return c;
    const double peak=std::max({0.f,c.r,c.g,c.b});
    return scale(c,gain/(1+(gain-1)*peak));
}
std::vector<Star> starCatalog(std::uint64_t seed,unsigned count) {
    if(count>20000) throw std::invalid_argument("Star catalog is bounded to 20000 stars");
    std::vector<Star> stars;stars.reserve(count);
    for(unsigned i=0;i<count;++i) {
        const auto id=hash64(seed^hash64(i+710235));
        const auto p=direction(std::asin(2*randomUnit(id)-1),tau*randomUnit(id+1));
        const double magnitude=i<24 ? -.8+3*randomUnit(id+2) : 1.5+5*std::pow(randomUnit(id+2),.32);
        const double tint=randomUnit(id+3);
        const Color color=tint<.30 ? blend({1,.55f,.31f},{1,.95f,.80f},tint/.30) : blend({1,.95f,.80f},{.58f,.72f,1},(tint-.30)/.70);
        stars.push_back({p,magnitude,color});
    }
    return stars;
}
double solarHourTime(const Config& c,Vec3 observer,double reference,double hour) {
    if(!std::isfinite(hour) || hour<0 || hour>24 || !std::isfinite(reference)) throw std::invalid_argument("Solar hour must be 0..24");
    double time=std::floor(reference/c.day)*c.day+hour*c.day/24;
    for(int i=0;i<5;++i) {
        const double angle=std::remainder(longitude(observer)-longitude(orbit(c,time).sunDirection),tau);
        time+=std::remainder((hour-12)*tau/24-angle,tau)*c.day/tau;
    }
    return time;
}
std::optional<SkyScene> skyScene(std::string_view name) {
    if(name=="day") return SkyScene::Day;
    if(name=="dusk") return SkyScene::Dusk;
    if(name=="moonlit") return SkyScene::Moonlit;
    if(name=="moonless") return SkyScene::Moonless;
    return {};
}
double skySceneTime(const Config& c,Vec3 up,double reference,SkyScene scene) {
    up=normalized(up);
    const double noon=solarHourTime(c,up,reference,12);
    const auto sunHeight=[&](double t){return dot(up,orbit(c,t).sunDirection);};
    if(scene==SkyScene::Day) {
        if(sunHeight(noon)>.08) return noon;
        // A local noon during the polar winter can still be completely dark.
        double best=noon;
        for(int i=1;i<=48;++i) {
            const double t=solarHourTime(c,up,noon+i*c.year/48,12);
            if(sunHeight(t)>sunHeight(best)) best=t;
        }
        return best;
    }
    if(scene==SkyScene::Dusk) {
        const double target=std::sin(radians(-4));
        double best=noon,difference=2;
        // Try the present evening first. At a pole the crossing may be seasonal.
        const auto crossing=[&](double lo,double hi) {
            for(int j=0;j<28;++j) {
                const double mid=.5*(lo+hi);
                if(sunHeight(mid)>target) lo=mid;else hi=mid;
            }
            return .5*(lo+hi);
        };
        double previous=noon;
        for(int i=0;i<49;++i) {
            const double lo=solarHourTime(c,up,noon+i*c.year/48,12),hi=lo+c.day*.5;
            if(sunHeight(lo)>=target && sunHeight(hi)<=target) return crossing(lo,hi);
            if(sunHeight(previous)>=target && sunHeight(lo)<=target) return crossing(previous,lo);
            for(double t:{lo,hi}) if(std::abs(sunHeight(t)-target)<difference) {difference=std::abs(sunHeight(t)-target);best=t;}
            previous=hi;
        }
        return best;
    }
    double best=noon,bestScore=-10;
    const auto consider=[&](double t) {
        const auto m=moonPosition(c,up,0,t);
        const double darkness=smoothstep(.035,.27,-sunHeight(t));
        const double visible=smoothstep(0.,.6,std::sin(m.elevation));
        const double phase=scene==SkyScene::Moonlit ? m.illuminated : 1-m.illuminated;
        const double score=2*darkness+phase+(scene==SkyScene::Moonlit ? .40*visible : .12*(1-visible))-.00002*std::abs(t-reference)/c.day;
        if(score>bestScore) {bestScore=score;best=t;}
    };
    for(int d=0;d<32;++d) for(double hours:{-3.,0.,3.}) consider(noon+(d+.5+hours/24)*c.day);
    if(sunHeight(best)>-.14 || (scene==SkyScene::Moonlit && moonPosition(c,up,0,best).elevation<.15)) {
        for(int season=1;season<=12;++season) for(int d=0;d<30;d+=2)
            consider(noon+season*c.year/12+(d+.5)*c.day);
    }
    return best;
}
} // namespace planet
