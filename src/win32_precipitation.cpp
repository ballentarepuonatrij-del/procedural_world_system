#include "planet/renderer.hpp"
#include <chrono>

namespace planet {
namespace {
constexpr int tileSize=64,tiles=8;
constexpr unsigned drizzleTile=0,dropTile=1,grainTile=2,firstFlakeTile=3;
using Texel=std::array<unsigned char,4>;

unsigned char channel(double x) {return static_cast<unsigned char>(std::lround(255*clamp(x,0.,1.)));}

Texel particleTexel(unsigned tile,double x,double v) {
    double alpha=0,shade=1;
    const double y=2*v-1;
    if(tile==drizzleTile || tile==dropTile) {
        const bool large=tile==dropTile;
        const double bead=std::exp(-std::pow((v-.18)/.12,2));
        const double width=(large ? .52 : .68)*(1-.60*v)+(large ? .38 : .14)*bead;
        alpha=(1-smoothstep(.43*width,width,std::abs(x)))*smoothstep(.018,.12,v)*(1-smoothstep(.70,.98,v))*(1-.38*v);
        // A shaded edge against the sky and a pale highlight against dark ground.
        shade=.48+.51*(1-smoothstep(.03,.72,std::abs(x/width+.18)))+.16*bead;
    } else if(tile==grainTile) {
        const double edge=std::abs(x)*1.15+std::abs(y)*.88;
        alpha=1-smoothstep(.62,.95,edge);
        shade=.75+.24*(1-smoothstep(.1,.75,std::abs(x+.16)));
    } else {
        const unsigned variant=tile-firstFlakeTile;
        const double turn=variant*1.73;
        const int lobes=3+static_cast<int>(variant%3);
        double edge=std::hypot(x,y)-.42;
        for(int i=0;i<lobes;++i) {
            const double angle=turn+i*tau/lobes;
            const double radius=.27+.14*randomUnit(31*variant+static_cast<unsigned>(i));
            edge=std::min(edge,std::hypot(x-.43*std::cos(angle),y-.40*std::sin(angle))-radius);
        }
        alpha=1-smoothstep(-.075,.075,edge);
        shade=.79+.16*(1-smoothstep(-.16,.045,edge))+.055*y;
    }
    return {channel(shade*.95),channel(shade*.985),channel(shade),channel(alpha)};
}

// In the terrain's east/up/north frame camera() looks down GL's negative Z.
struct ParticleCamera {
    Vec3 right,up,forward;
    double halfWidth,halfHeight,pixelAngle;
    ParticleCamera(const Explorer& explorer,const ViewState& view) {
        forward=explorer.forward();
        right=normalized(cross(explorer.up(),forward));
        up=normalized(cross(forward,right));
        halfHeight=std::tan(radians(36));
        halfWidth=halfHeight*view.width/view.height;
        pixelAngle=2*halfHeight/std::min(view.height,900);
    }
    Vec3 project(Vec3 displacement) const {
        return {dot(displacement,right),dot(displacement,up),-dot(displacement,forward)};
    }
    bool visible(Vec3 p) const {
        return p.z<-.30 && std::abs(p.x)<-p.z*halfWidth+.5 && std::abs(p.y)<-p.z*halfHeight+.5;
    }
};
}

void Renderer::initPrecipitationTexture() {
    std::vector<Texel> pixels(tileSize*tileSize*tiles);
    for(unsigned tile=0;tile<tiles;++tile) for(int y=0;y<tileSize;++y) for(int x=0;x<tileSize;++x) {
        const auto i=(static_cast<std::size_t>(y)*tiles+tile)*tileSize+static_cast<unsigned>(x);
        pixels[i]=particleTexel(tile,2*(x+.5)/tileSize-1,(y+.5)/tileSize);
    }
    glGenTextures(1,&precipitationTexture_);glBindTexture(GL_TEXTURE_2D,precipitationTexture_);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,tileSize*tiles,tileSize,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
}

void Renderer::drawPrecipitation(const World& world,const Explorer& explorer,const Simulation& simulation,const ViewState& view,
                                 Vec3 eye,const SnowAtmosphere& snowAir) {
    using Clock=std::chrono::steady_clock;
    const auto start=Clock::now();
    const auto& weather=simulation.weather;
    const auto& snow=simulation.water.snow;
    const auto air=weather.sample(explorer.up());
    const bool snowPreset=snow.enabled() && snow.experiment()!=SnowExperiment::Natural;
    const double temperature=air.temperature+.0065*(weather.layerAltitude()-explorer.altitude());
    const double solid=snow.enabled() ? snowFraction(temperature,air.humidity) : 0.;
    const double liquid=snowPreset ? snowAir.forcing.precipitation*(1-snowAir.fraction)*3.6e6 : air.rainRate*3600*(1-solid);
    const double layer=1-smoothstep(weather.layerAltitude()+100,weather.layerAltitude()+650,explorer.altitude());
    const double rain=(liquid+simulation.rainExperiment())*layer;
    if(rain<=0 && snowAir.fallingMmH<=0 && snowAir.blowing<=0) return;

    const ParticleCamera camera(explorer,view);
    const auto ambient=exposedColor(lighting_.ambient,exposure_);
    const double light=clamp(.05+.56*std::sqrt(ambient.g)+.59*lighting_.daylight+.23*lighting_.twilight+
                             .15*std::sqrt(clamp(lighting_.moonLux/.18,0.,1.)),.05,1.);
    particleVertices_.clear();
    const auto emit=[&](Vec3 p,double axisX,double axisY,double halfWidth,double halfLength,unsigned tile,double alpha) {
        const double distance=length(p);
        alpha*=smoothstep(.35,1.15,distance);
        if(alpha<.012) return false;
        const double lamp=view.headlamp ? .73*(1-smoothstep(3.,16.,distance))*smoothstep(.84,.97,-p.z/distance) : 0.;
        const double value=std::min(1.,light+lamp);
        const Texel color{channel(value*.96),channel(value*.99),channel(value),channel(alpha)};
        const double x=axisY*halfWidth,y=-axisX*halfWidth,a=axisX*halfLength,b=axisY*halfLength;
        const auto vertex=[&](double u,double v,double dx,double dy) {
            particleVertices_.push_back({static_cast<float>((tile+u)/tiles),static_cast<float>(v),color,
                                         static_cast<float>(p.x+dx),static_cast<float>(p.y+dy),static_cast<float>(p.z)});
        };
        vertex(0,0,-x-a,-y-b);vertex(1,0,x-a,y-b);
        vertex(1,1,x+a,y+b);vertex(0,1,-x+a,-y+b);
        return true;
    };
    if(rain>0) {
        const Vec3 anchor=weather.directionAt(0,0),e=east(anchor),n=north(anchor);
        const Vec3 observer{dot(eye,e),explorer.altitude(),dot(eye,n)};
        const Vec3 wind{dot(air.velocity,e)*.7,0,dot(air.velocity,n)*.7};
        sampleRain(rainDrops_,world.config().seed,rain,view.seconds,observer,wind);
        const auto toWorld=[&](Vec3 v){return e*v.x+explorer.up()*v.y+n*v.z;};
        for(const auto& drop:rainDrops_) {
            const auto p=camera.project(toWorld(drop.offset));
            if(!camera.visible(p)) continue;
            const auto velocity=camera.project(toWorld(drop.velocity));
            const double projected=std::hypot(velocity.x,velocity.y),pixel=-p.z*camera.pixelAngle;
            const double minWidth=drop.large ? 2.05+.7*drop.size : 1.48+.38*drop.size;
            const double width=pixel*clamp((drop.large ? .014 : .004)/pixel,minWidth,minWidth*1.75);
            const double shutter=drop.large ? .048+.019*drop.size : .035+.016*drop.size;
            const double sideOn=projected/length(drop.velocity);
            const double extent=clamp(projected*shutter*.5,width*(1.+sideOn), (drop.large ? 22. : 7.)*pixel);
            const double ax=projected>.001 ? -velocity.x/projected : 0,ay=projected>.001 ? -velocity.y/projected : 1;
            if(emit(p,ax,ay,width,extent,drop.large ? dropTile : drizzleTile,drop.opacity*(drop.large ? .97 : .91))) ++rainCount_;
        }
    }
    const auto afterRain=Clock::now();
    if(snowAir.fallingMmH>0 || snowAir.blowing>0) {
        const auto flakes=snow.particles(world,weather,explorer.up(),explorer.altitude());
        const auto wind=east(explorer.up())*snowAir.forcing.wind.east+north(explorer.up())*snowAir.forcing.wind.north;
        for(const auto& flake:flakes) {
            const auto p=camera.project(flake.up*(world.config().radius+flake.altitude)-eye);
            if(!camera.visible(p)) continue;
            const double pixel=-p.z*camera.pixelAngle;
            const double minRadius=flake.coarse ? 2.8+1.1*(flake.radius-.023)/.024 : 1.19+.45*(flake.radius-.005)/.005;
            const double radius=pixel*clamp(flake.radius/pixel,minRadius,flake.coarse ? 9. : 2.8);
            double ax=0,ay=1;
            unsigned tile=grainTile;
            double aspect=1.65;
            if(flake.coarse) {
                ax=std::sin(flake.angle);ay=std::cos(flake.angle);
                tile=firstFlakeTile+flake.shape;aspect=1.13;
            } else {
                const auto velocity=camera.project(wind-explorer.up()*(flake.blowing ? .05 : 1.7));
                const double speed=std::hypot(velocity.x,velocity.y);
                if(speed>.001) {ax=velocity.x/speed;ay=velocity.y/speed;}
                if(flake.blowing) aspect=2.1;
            }
            if(emit(p,ax,ay,radius,radius*aspect,tile,flake.opacity*(flake.coarse ? .98 : .9))) {
                ++snowCount_;if(flake.coarse) ++coarseSnowCount_;if(flake.blowing) ++blowingSnowCount_;
            }
        }
    }
    if(!particleVertices_.empty()) {
        glPushAttrib(GL_ENABLE_BIT|GL_DEPTH_BUFFER_BIT|GL_COLOR_BUFFER_BIT|GL_TEXTURE_BIT|GL_CURRENT_BIT);
        glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
        glMatrixMode(GL_MODELVIEW);glPushMatrix();glLoadIdentity();
        glEnable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_LIGHTING);glDisable(GL_FOG);
        glDisable(GL_CULL_FACE);glDisable(GL_ALPHA_TEST);
        glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        glEnable(GL_TEXTURE_2D);glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_MODULATE);glBindTexture(GL_TEXTURE_2D,precipitationTexture_);
        glInterleavedArrays(GL_T2F_C4UB_V3F,sizeof(ParticleVertex),particleVertices_.data());
        glDrawArrays(GL_QUADS,0,static_cast<GLsizei>(particleVertices_.size()));
        glPopMatrix();glPopClientAttrib();glPopAttrib();
    }
    const auto elapsed=[](auto a,auto b){return std::chrono::duration<double,std::milli>(b-a).count();};
    timings_.weather+=elapsed(start,afterRain);
    (snowCount_ ? timings_.snow : timings_.weather)+=elapsed(afterRain,Clock::now());
}
}
