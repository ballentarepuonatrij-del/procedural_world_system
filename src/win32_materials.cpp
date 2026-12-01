#include "planet/win32_materials.hpp"
#include "planet/caustics.hpp"
#include <windows.h>
#include <GL/gl.h>
#include <cstring>

namespace planet {
namespace {
template<class T> T entry(const char* name) {
    const auto p=wglGetProcAddress(name);const auto address=reinterpret_cast<std::uintptr_t>(p);
    if(address<=3 || address==~std::uintptr_t{}) return nullptr;
    T result{};static_assert(sizeof(result)==sizeof(p));std::memcpy(&result,&p,sizeof(result));return result;
}
constexpr const char* vertexShader=R"GLSL(#version 120
uniform mat3 worldBasis,waterBasis;
uniform vec3 origin,waterOrigin,opticalOrigin,causticOrigin,landscapeOrigin;
uniform vec4 waterGrid;
uniform float radius,sunEnabled,lampEnabled,causticStrength;
varying vec3 texPosition,worldNormal,eyePosition,eyeNormal,illumination;
varying vec4 weights;
varying vec2 waterUV;
varying float backgroundWetness;
varying vec4 causticReceiver;
varying vec3 bedding;
void main() {
    // Match fixed-function shadow volumes exactly, including depth rounding.
    gl_Position=ftransform();
    eyePosition=(gl_ModelViewMatrix*gl_Vertex).xyz;
    eyeNormal=normalize(gl_NormalMatrix*gl_Normal);
    illumination=gl_LightModel.ambient.rgb*gl_MultiTexCoord0.z+gl_LightSource[0].diffuse.rgb*sunEnabled*
        max(dot(eyeNormal,normalize(gl_LightSource[0].position.xyz)),0.0);
    if(lampEnabled>0.5) {
        vec3 delta=gl_LightSource[1].position.xyz-eyePosition;
        float d=length(delta);
        float falloff=1.0/(gl_LightSource[1].constantAttenuation+gl_LightSource[1].linearAttenuation*d+gl_LightSource[1].quadraticAttenuation*d*d);
        illumination+=gl_LightSource[1].diffuse.rgb*max(dot(eyeNormal,normalize(delta)),0.0)*falloff;
    }
    worldNormal=worldBasis*gl_Normal;
    vec3 worldOffset=worldBasis*gl_Vertex.xyz;
    texPosition=(worldOffset+origin)/8.0;
    gl_TexCoord[0]=vec4((worldOffset+landscapeOrigin)/8192.0,gl_Normal.y);
    vec3 hyd=waterBasis*gl_Vertex.xyz+waterOrigin;
    causticReceiver=vec4(0.0);
    if(causticStrength>0.001) {
        vec3 bed=waterBasis*gl_Vertex.xyz+opticalOrigin;
        causticReceiver.w=bed.z+dot(bed.xy,bed.xy)/(2.0*radius);
        // The long waves vary slowly across a terrain triangle. Interpolate
        // their bend and sample the fine refracted pattern per fragment.
        vec3 p=texPosition+causticOrigin,angle=p*(6.2831853/128.0);
        causticReceiver.xyz=p+0.57*sin(5.0*angle.yzx+3.0*angle.zxy-4.0*angle)
                             +0.29*sin(7.0*angle.zxy-5.0*angle.yzx+2.0*angle+1.7);
    }
    waterUV=((hyd.xy/max(hyd.z,1.0)*radius-waterGrid.xy)*waterGrid.z+0.5)/waterGrid.w;
    weights=gl_MultiTexCoord1;
    backgroundWetness=gl_MultiTexCoord2.x;
    bedding=gl_MultiTexCoord2.yzw*weights.x;
    gl_FrontColor=gl_Color;
}
)GLSL";
constexpr const char* fragmentShader=R"GLSL(#version 120
uniform sampler2D patterns,moisture,waterOptics,causticMap,bedSequence,landscapeMap;
uniform vec3 sandstone,shale,limestone;
uniform vec4 opticalRange;
uniform vec3 opticalSun,causticAxes;
uniform float causticStrength;
uniform float sunEnabled,lampEnabled,fogMode,waterEnabled,detailStrength;
varying vec3 texPosition,worldNormal,eyePosition,eyeNormal,illumination;
varying vec4 weights;
varying vec2 waterUV;
varying float backgroundWetness;
varying vec4 causticReceiver;
varying vec3 bedding;
// Each texel describes one seeded sedimentary bed. Reserve the first two
// entries for its predecessors at the basement contact.
vec3 sampleBed(float index) {
    float entry=index+2.0;
    return texture2D(bedSequence,(vec2(mod(entry,64.0),floor(entry/64.0))+0.5)/vec2(64.0,32.0)).rgb;
}
vec3 bedColor(vec3 bed,float carbonate) {
    vec3 mineral=bed.g<carbonate ? limestone : (bed.g<carbonate+(1.0-carbonate)*0.58 ? sandstone : shale);
    return mineral*(2.0*bed.b);
}
vec3 sedimentColor(float position,float carbonate) {
    float index=floor(position);
    vec3 layer=sampleBed(index);
    if(position<index+layer.r) {index-=1.0;layer=sampleBed(index);}
    vec3 color=bedColor(layer,carbonate);
    float fromContact=position-index-layer.r;
    if(fromContact<0.12*1.62) {
        float width=1.0+sampleBed(index+1.0).r-layer.r;
        color=mix(bedColor(sampleBed(index-1.0),carbonate),color,smoothstep(0.0,0.12*width,fromContact));
    }
    return color;
}
float transmittedFlux(vec2 uv,float cover) {
    vec4 flux=texture2D(causticMap,uv);
    return mix(flux.r,flux.a,cover);
}
void main() {
    vec4 w=max(weights,vec4(0.0));w/=max(dot(w,vec4(1.0)),0.001);
    float distanceToEye=length(eyePosition);
    float detail=0.0;
    vec3 axis=abs(worldNormal);axis*=axis;axis*=axis;
    axis/=max(axis.x+axis.y+axis.z,0.001);
    if(detailStrength>0.001 && distanceToEye<240.0) {
        vec4 grain=texture2D(patterns,texPosition.yz)*axis.x+
                   texture2D(patterns,texPosition.zx)*axis.y+
                   texture2D(patterns,texPosition.xy)*axis.z;
        detail=(dot(grain,w)-0.5)*(1.0-smoothstep(80.0,240.0,distanceToEye))*detailStrength;
    }
    float landscapeFade=smoothstep(90.0,420.0,distanceToEye);
    float exposure=0.0;
    if(landscapeFade>0.0) {
        vec3 p=gl_TexCoord[0].xyz;
        vec4 broad=texture2D(landscapeMap,p.yz)*axis.x+texture2D(landscapeMap,p.zx)*axis.y+texture2D(landscapeMap,p.xy)*axis.z;
        vec4 middle=texture2D(landscapeMap,p.zy*8.0+0.31)*axis.x+texture2D(landscapeMap,p.xz*8.0+0.31)*axis.y+texture2D(landscapeMap,p.yx*8.0+0.31)*axis.z;
        vec4 scale=mix(middle,broad,0.52);
        detail+=landscapeFade*(dot(w,scale)-0.50)*1.45;
        exposure=landscapeFade*w.w*smoothstep(0.055,0.42,1.0-gl_TexCoord[0].w)
            *(1.0-smoothstep(0.34,0.52,scale.r))*0.58;
    }
    float wetness=backgroundWetness;
    bool inWaterGrid=waterUV.x>0.0 && waterUV.y>0.0 && waterUV.x<1.0 && waterUV.y<1.0;
    vec2 shoreWater=vec2(0.0);
    if((waterEnabled>0.5 || causticStrength>0.001) && inWaterGrid) {
        vec4 wet=texture2D(moisture,waterUV);
        vec2 border=min(waterUV*64.0-0.5,63.5-waterUV*64.0);
        shoreWater=smoothstep(vec2(0.0),vec2(0.5),wet.gb);
        if(waterEnabled>0.5) wetness=mix(backgroundWetness,wet.r,wet.a*smoothstep(0.0,4.0,min(border.x,border.y)));
    }
    float dark=1.0-wetness*dot(w,vec4(0.28,0.42,0.34,0.08));
    vec3 dry=gl_Color.rgb;
    vec3 profile=bedding/max(weights.x,0.001);
    float footprint=fwidth(profile.x);
    if(w.x>0.94 && profile.x>0.0 && profile.x<2044.0 && distanceToEye<850.0 && detailStrength>0.001) {
        float clear=smoothstep(0.94,1.0,w.x)*smoothstep(0.0,0.2,profile.x)*detailStrength;
        clear*=(1.0-smoothstep(0.18,0.60,footprint))*(1.0-smoothstep(500.0,850.0,distanceToEye));
        dry=mix(dry,sedimentColor(profile.x,profile.y)*profile.z,clear);
    }
    vec3 albedo=mix(dry,vec3(0.36,0.36,0.35),exposure)*dark*(1.0+detail*1.5);
    vec3 color=albedo*illumination;
    if(causticStrength>0.001 && sunEnabled>0.5 && distanceToEye<180.0 && inWaterGrid) {
        vec4 water=texture2D(waterOptics,waterUV);
        float depth=opticalRange.x+water.r*opticalRange.y-causticReceiver.w;
        if(water.a>0.8 && depth>0.0 && depth<24.0) {
            vec2 border=min(waterUV*64.0-0.5,63.5-waterUV*64.0);
            float fade=smoothstep(0.0,4.0,min(border.x,border.y))*(1.0-smoothstep(100.0,180.0,distanceToEye));
            vec3 p=causticReceiver.xyz-opticalSun*(depth/8.0);
            float flux=0.0;
            if(causticAxes.x>0.0) flux+=causticAxes.x*transmittedFlux(p.yz,water.g);
            if(causticAxes.y>0.0) flux+=causticAxes.y*transmittedFlux(p.zx,water.g);
            if(causticAxes.z>0.0) flux+=causticAxes.z*transmittedFlux(p.xy,water.g);
            float contrast=flux*8.0-1.0;
            // Only persistently submerged bed can focus light beneath the surf.
            float excursion=max(shoreWater.x*opticalRange.z,shoreWater.y*opticalRange.w)*(1.0-water.g);
            float transmission=smoothstep(excursion,excursion+0.12,depth)*(1.0-smoothstep(12.0,24.0,depth))*exp(-depth*0.10)*water.b;
            float light=max(dot(normalize(eyeNormal),normalize(gl_LightSource[0].position.xyz)),0.0);
            color+=albedo*gl_LightSource[0].diffuse.rgb*light*contrast*0.9*transmission*fade*smoothstep(0.8,1.0,water.a)*causticStrength;
        }
    }
    if(wetness>0.001 && sunEnabled>0.5) {
        vec3 n=normalize(eyeNormal),l=normalize(gl_LightSource[0].position.xyz);
        float ndl=max(dot(n,l),0.0);
        float roughness=mix(dot(w,vec4(0.82,0.96,0.91,0.78)),0.24+0.4*w.w,wetness);
        vec3 viewDirection=-eyePosition/max(distanceToEye,0.001);
        vec3 halfVector=normalize(l+viewDirection);
        float fresnel=0.025+0.22*pow(1.0-max(dot(n,viewDirection),0.0),5.0);
        float spec=pow(max(dot(n,halfVector),0.0),mix(10.0,100.0,1.0-roughness))*fresnel*wetness*ndl;
        color+=gl_LightSource[0].diffuse.rgb*spec;
    }
    float fogDistance=abs(eyePosition.z)*gl_Fog.density;
    float fog=fogMode<0.5 ? 1.0 : exp(fogMode<1.5 ? -fogDistance : -fogDistance*fogDistance);
    gl_FragColor=vec4(mix(gl_Fog.color.rgb,color,clamp(fog,0.0,1.0)),1.0);
}
)GLSL";
}
struct TerrainMaterials::Impl {
    using CreateShader=GLuint(APIENTRY*)(GLenum);using ShaderSource=void(APIENTRY*)(GLuint,GLsizei,const char* const*,const GLint*);
    using Action=void(APIENTRY*)(GLuint);using GetStatus=void(APIENTRY*)(GLuint,GLenum,GLint*);
    using CreateProgram=GLuint(APIENTRY*)();using Attach=void(APIENTRY*)(GLuint,GLuint);
    using Location=GLint(APIENTRY*)(GLuint,const char*);using Integer=void(APIENTRY*)(GLint,GLint);using Real=void(APIENTRY*)(GLint,GLfloat);
    using Vector3=void(APIENTRY*)(GLint,GLfloat,GLfloat,GLfloat);using Vector4=void(APIENTRY*)(GLint,GLfloat,GLfloat,GLfloat,GLfloat);
    using Matrix=void(APIENTRY*)(GLint,GLsizei,GLboolean,const GLfloat*);using Active=void(APIENTRY*)(GLenum);
    using Coord=void(APIENTRY*)(GLenum,GLfloat,GLfloat,GLfloat,GLfloat);
    CreateShader createShader=entry<CreateShader>("glCreateShader");ShaderSource shaderSource=entry<ShaderSource>("glShaderSource");
    Action compile=entry<Action>("glCompileShader"),deleteShader=entry<Action>("glDeleteShader"),link=entry<Action>("glLinkProgram"),use=entry<Action>("glUseProgram"),deleteProgram=entry<Action>("glDeleteProgram");
    GetStatus shaderStatus=entry<GetStatus>("glGetShaderiv"),programStatus=entry<GetStatus>("glGetProgramiv");
    CreateProgram createProgram=entry<CreateProgram>("glCreateProgram");Attach attach=entry<Attach>("glAttachShader");
    Location location=entry<Location>("glGetUniformLocation");Integer integer=entry<Integer>("glUniform1i");Real real=entry<Real>("glUniform1f");
    Vector3 vector3=entry<Vector3>("glUniform3f");Vector4 vector4=entry<Vector4>("glUniform4f");Matrix matrix=entry<Matrix>("glUniformMatrix3fv");
    Active active=entry<Active>("glActiveTexture");Coord coord=entry<Coord>("glMultiTexCoord4f");
    GLuint program=0,texture=0,wetTexture=0;GLint previousProgram=0,previousActive=0,previousWetTexture=0,previousTexture=0;
    bool bound=false,waterEnabled=false;
    bool waterDirty=true;
    std::uint64_t wetSteps=0,wetRevision=0,wetSeed=0;
    Vec3 wetAnchor{};double wetX=0,wetZ=0;
    std::array<GLint,18> uniforms{};
    GLuint opticsTexture=0,causticTexture=0;GLint previousOptics=0,previousCaustic=0;
    GLuint bedTexture=0,landscapeTexture=0;GLint previousBed=0,previousLandscape=0;
    std::optional<std::uint64_t> bedSeed;
    CausticMap waterRays,iceRays;WaterOpticsMap optics;
    Vec3 lastSun{},iceSun{};double lastTime=-1e30,lastRoughness=-1;
    std::uint64_t opticalUpdates=0;bool opticsActive=false,iceMapReady=false;
    std::optional<std::uint64_t> opticalSeed;
    ~Impl() {if(program) deleteProgram(program);for(auto id:{texture,wetTexture,opticsTexture,causticTexture,bedTexture,landscapeTexture}) if(id) glDeleteTextures(1,&id);}
    void prepareBeds(std::uint64_t seed) {
        if(bedSeed==seed) return;
        const auto sequence=sedimentSequenceSeed(seed);
        std::array<GLushort,64*32*4> pixels{};
        const auto encode=[](double value) {return static_cast<GLushort>(std::lround(value*65535));};
        for(int i=0;i<64*32;++i) {
            const auto bed=sedimentaryBed(sequence,i-2);
            pixels[4*i]=encode(bed.offset);
            pixels[4*i+1]=encode(bed.composition);
            pixels[4*i+2]=encode(bed.brightness*.5);
        }
        GLint previous=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&previous);
        glBindTexture(GL_TEXTURE_2D,bedTexture);
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,64,32,GL_RGBA,GL_UNSIGNED_SHORT,pixels.data());
        glBindTexture(GL_TEXTURE_2D,static_cast<GLuint>(previous));bedSeed=seed;
    }
    void setup() {
        if(!createShader || !shaderSource || !compile || !deleteShader || !link || !use || !deleteProgram || !shaderStatus || !programStatus || !createProgram || !attach || !location || !integer || !real || !vector3 || !vector4 || !matrix || !active || !coord) return;
        const auto shader=[&](GLenum kind,const char* source) {
            const auto id=createShader(kind);shaderSource(id,1,&source,nullptr);compile(id);GLint ok=0;shaderStatus(id,0x8B81,&ok);
            if(!ok) {deleteShader(id);return GLuint{};}return id;
        };
        const auto vertex=shader(0x8B31,vertexShader),fragment=shader(0x8B30,fragmentShader);
        if(vertex && fragment) {program=createProgram();attach(program,vertex);attach(program,fragment);link(program);GLint ok=0;programStatus(program,0x8B82,&ok);if(!ok) {deleteProgram(program);program=0;}}
        if(vertex) deleteShader(vertex);
        if(fragment) deleteShader(fragment);
        if(!program) return;
        GLint previous=0;glGetIntegerv(0x8B8D,&previous);use(program);
        integer(location(program,"patterns"),0);integer(location(program,"moisture"),1);
        integer(location(program,"waterOptics"),2);integer(location(program,"causticMap"),3);
        integer(location(program,"bedSequence"),4);integer(location(program,"landscapeMap"),5);
        for(auto rock:{Rock::Sandstone,Rock::Shale,Rock::Limestone}) {
            const auto color=rockBaseColor(rock);
            vector3(location(program,rockName(rock).data()),color.r,color.g,color.b);
        }
        constexpr std::array names{"worldBasis","waterBasis","origin","waterOrigin","waterGrid","radius","sunEnabled","lampEnabled","fogMode","waterEnabled","detailStrength","opticalOrigin","opticalRange","opticalSun","causticStrength","causticOrigin","causticAxes","landscapeOrigin"};
        for(std::size_t i=0;i<names.size();++i) uniforms[i]=location(program,names[i]);
        use(static_cast<GLuint>(previous));
        glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
        int level=0;for(const auto& mip:makeMaterialTexture()) glTexImage2D(GL_TEXTURE_2D,level++,GL_RGBA,mip.size,mip.size,0,GL_RGBA,GL_UNSIGNED_BYTE,mip.rgba.data());
        glGenTextures(1,&landscapeTexture);glBindTexture(GL_TEXTURE_2D,landscapeTexture);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
        level=0;for(const auto& mip:makeMaterialTexture(256,true)) glTexImage2D(GL_TEXTURE_2D,level++,GL_RGBA,mip.size,mip.size,0,GL_RGBA,GL_UNSIGNED_BYTE,mip.rgba.data());
        glGenTextures(1,&wetTexture);glBindTexture(GL_TEXTURE_2D,wetTexture);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,0x812F);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,0x812F);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,64,64,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        glGenTextures(1,&bedTexture);glBindTexture(GL_TEXTURE_2D,bedTexture);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,0x812F);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,0x812F);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16,64,32,0,GL_RGBA,GL_UNSIGNED_SHORT,nullptr);
        glGenTextures(1,&opticsTexture);glBindTexture(GL_TEXTURE_2D,opticsTexture);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,0x812F);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,0x812F);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16,64,64,0,GL_RGBA,GL_UNSIGNED_SHORT,nullptr);
        glGenTextures(1,&causticTexture);glBindTexture(GL_TEXTURE_2D,causticTexture);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
        glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE_ALPHA,64,64,0,GL_LUMINANCE_ALPHA,GL_UNSIGNED_BYTE,nullptr);
    }
};
TerrainMaterials::TerrainMaterials()=default;
TerrainMaterials::~TerrainMaterials()=default;
void TerrainMaterials::initialize(bool enabled) {if(enabled) {impl_=std::make_unique<Impl>();impl_->setup();}}
void TerrainMaterials::invalidate() {if(impl_) {impl_->waterDirty=true;impl_->lastTime=-1e30;impl_->iceMapReady=false;}}
const char* TerrainMaterials::backend() const {return impl_ && impl_->program ? "triplanar-glsl" : "fixed-function";}
std::uint64_t TerrainMaterials::causticUpdates() const {return impl_ ? impl_->opticalUpdates : 0;}
bool TerrainMaterials::causticsActive() const {return impl_ && impl_->opticsActive;}
void TerrainMaterials::vertex(const TerrainVertex& v) const {
    const bool shader=impl_ && impl_->program;
    auto color=shader ? v.color : wetMaterialColor(v.color,v.material);
    const double rangeSquared=v.position.x*v.position.x+v.position.z*v.position.z;
    if(!shader && rangeSquared>90.*90.) {
        // In fixed-function OpenGL the broad albedo is sampled during list upload.
        // The mesh's UVs are in quarter-metres of planet coordinates.
        static const auto landscape=makeMaterialTexture(64,true).front();
        const double x=v.u/32.,y=v.v/32.;
        const int ix=static_cast<int>(std::floor(x)),iy=static_cast<int>(std::floor(y));
        const double fx=x-ix,fy=y-iy;
        const auto texel=[&](int u,int t) {
            const auto base=static_cast<std::size_t>(((t&63)*64+(u&63))*4);
            double tone=0;
            for(std::size_t c=0;c<4;++c) tone+=v.material.weights[c]*landscape.rgba[base+c]/255.;
            return tone;
        };
        const double tone=mix(mix(texel(ix,iy),texel(ix+1,iy),fx),mix(texel(ix,iy+1),texel(ix+1,iy+1),fx),fy);
        const auto gain=static_cast<float>(1+1.3*(tone-.5)*smoothstep(90,420,std::sqrt(rangeSquared)));
        color={color.r*gain,color.g*gain,color.b*gain};
    }
    glColor3f(color.r,color.g,color.b);glNormal3d(v.normal.x,v.normal.y,v.normal.z);
    glTexCoord3d(v.u,v.v,v.skyView);
    if(!shader) {
        const GLfloat ambient[]{color.r*v.skyView,color.g*v.skyView,color.b*v.skyView,1};
        glMaterialfv(GL_FRONT_AND_BACK,GL_AMBIENT,ambient);
    }
    if(shader) {
        const auto& w=v.material.weights;const auto& bed=v.material.bedding;
        impl_->coord(0x84C1,w[0],w[1],w[2],w[3]);impl_->coord(0x84C2,v.material.backgroundWetness,bed.position,bed.carbonate,bed.brightness);
    }
    glVertex3d(v.position.x,v.position.y,v.position.z);
}
void TerrainMaterials::prepare(const World& world,const Hydrology& water,Vec3 anchor,Vec3 eastAxis,Vec3 northAxis,double detailStrength,
                               const WaterMotion& motion,Vec3 sun,double altitude,bool caustics) {
    if(!impl_ || !impl_->program) return;
    auto& p=*impl_;GLint previous=0;glGetIntegerv(0x8B8D,&previous);p.use(p.program);
    p.prepareBeds(world.config().seed);
    p.real(p.uniforms[10],static_cast<float>(detailStrength));
    const auto setVector=[&](GLint id,Vec3 v){p.vector3(id,static_cast<float>(v.x),static_cast<float>(v.y),static_cast<float>(v.z));};
    const auto setMatrix=[&](GLint id,Vec3 a,Vec3 b,Vec3 c) {
        const GLfloat values[]{static_cast<float>(a.x),static_cast<float>(a.y),static_cast<float>(a.z),static_cast<float>(b.x),static_cast<float>(b.y),static_cast<float>(b.z),static_cast<float>(c.x),static_cast<float>(c.y),static_cast<float>(c.z)};
        p.matrix(id,1,GL_FALSE,values);
    };
    setMatrix(p.uniforms[0],eastAxis,anchor,northAxis);setVector(p.uniforms[2],materialOrigin(anchor*world.config().radius));
    const Vec3 planetOrigin=anchor*world.config().radius;
    setVector(p.uniforms[17],{std::remainder(planetOrigin.x,8192.),std::remainder(planetOrigin.y,8192.),std::remainder(planetOrigin.z,8192.)});
    const Vec3 hyd=water.directionAt(0,0),he=east(hyd),hn=north(hyd);
    const auto project=[&](Vec3 v){return Vec3{dot(v,he),dot(v,hn),dot(v,hyd)};};
    setMatrix(p.uniforms[1],project(eastAxis),project(anchor),project(northAxis));
    setVector(p.uniforms[3],project(anchor*world.config().radius));
    setVector(p.uniforms[11],project((anchor-hyd)*world.config().radius));
    p.vector4(p.uniforms[4],static_cast<float>(water.cellX(0)),static_cast<float>(water.cellZ(0)),1.f/4,64);
    p.real(p.uniforms[5],static_cast<float>(world.config().radius));
    p.waterDirty=p.waterDirty || p.waterEnabled!=water.enabled();p.waterEnabled=water.enabled();
    if(p.waterDirty || p.wetSteps!=water.steps() || p.wetRevision!=water.revision() ||
       p.wetSeed!=world.config().seed || length(p.wetAnchor-hyd)>1e-12 || p.wetX!=water.cellX(0) || p.wetZ!=water.cellZ(0)) {
        std::array<unsigned char,64*64*4> pixels{};const auto& cells=water.grid().cells;
        for(std::size_t i=0;i<cells.size();++i) {
            const auto& cell=cells[i];const double saturation=cell.soil>0 ? cell.soilWater/(RunoffGrid::porosity*cell.soil) : 0;
            pixels[i*4]=static_cast<unsigned char>(std::lround(255*(cell.sea || cell.reservoir ? 1 : materialWetness(saturation,cell.water))));
            pixels[i*4+1]=cell.sea ? 255 : 0;
            pixels[i*4+2]=cell.reservoir && !cell.sea && cell.flowSpeed<=0 ? 255 : 0;
            pixels[i*4+3]=cell.masked ? 0 : 255;
        }
        GLint binding=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);glBindTexture(GL_TEXTURE_2D,p.wetTexture);
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,64,64,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        p.optics=waterOpticsMap(world,water);glBindTexture(GL_TEXTURE_2D,p.opticsTexture);
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,64,64,GL_RGBA,GL_UNSIGNED_SHORT,p.optics.pixels.data());glBindTexture(GL_TEXTURE_2D,static_cast<GLuint>(binding));
        p.waterDirty=false;p.wetSteps=water.steps();p.wetRevision=water.revision();p.wetSeed=world.config().seed;
        p.wetAnchor=hyd;p.wetX=water.cellX(0);p.wetZ=water.cellZ(0);
    }
    const auto localSun=project(sun);
    const double strength=caustics && p.optics.wet && altitude<p.optics.levelBase+p.optics.levelRange+220 ? detailStrength*smoothstep(.05,.3,localSun.z) : 0;
    p.opticsActive=strength>.001;p.real(p.uniforms[14],static_cast<float>(strength));
    if(p.opticsActive) {
        const double height=motion.significantHeight();
        p.vector4(p.uniforms[12],static_cast<float>(p.optics.levelBase),static_cast<float>(p.optics.levelRange),
                  static_cast<float>(ShoreWaves::amplitude(height,true)),static_cast<float>(ShoreWaves::amplitude(height,false)));
        const auto ray=refractLight(-localSun,{0,0,1},1,1.333);
        setVector(p.uniforms[13],ray.z<-.001 ? (he*ray.x+hn*ray.y)/-ray.z : Vec3{});
        const Vec3 origin=anchor*world.config().radius,material=materialOrigin(origin);
        const auto phase=[](double full,double small) {return (std::remainder(full,1024.)-small)/CausticMap::tile;};
        setVector(p.uniforms[15],{phase(origin.x,material.x),phase(origin.y,material.y),phase(origin.z,material.z)});
        const auto weight=[](double n) {const double n2=n*n,n4=n2*n2;return std::max(0.,n4*n4-.006);};
        const Vec3 axes{weight(anchor.x),weight(anchor.y),weight(anchor.z)};
        setVector(p.uniforms[16],axes/(axes.x+axes.y+axes.z));
    }
    const double roughness=motion.enabled() ? clamp(.55+length(motion.forcingWind())*.06,.55,1.4) : 0;
    const bool lightChanged=length(localSun-p.lastSun)>.001;
    const bool seedChanged=p.opticalSeed!=world.config().seed;
    if(seedChanged) p.iceMapReady=false;
    if(p.opticsActive && (seedChanged || std::abs(motion.seconds()-p.lastTime)>=.05 || lightChanged || roughness!=p.lastRoughness || (p.optics.hasIce && !p.iceMapReady))) {
        p.waterRays.update(localSun,motion.seconds(),roughness,false,world.config().seed);
        if(p.optics.hasIce && (!p.iceMapReady || length(localSun-p.iceSun)>.001)) {p.iceRays.update(localSun,0,1,true,world.config().seed);p.iceMapReady=true;p.iceSun=localSun;}
        std::array<unsigned char,64*64*2> pixels{};
        for(std::size_t i=0;i<64*64;++i) {pixels[2*i]=static_cast<unsigned char>(std::lround(clamp(p.waterRays.intensity()[i]/8.,0.,1.)*255));pixels[2*i+1]=static_cast<unsigned char>(std::lround(clamp(p.iceRays.intensity()[i]/8.,0.,1.)*255));}
        GLint binding=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);glBindTexture(GL_TEXTURE_2D,p.causticTexture);
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,64,64,GL_LUMINANCE_ALPHA,GL_UNSIGNED_BYTE,pixels.data());glBindTexture(GL_TEXTURE_2D,static_cast<GLuint>(binding));
        p.opticalSeed=world.config().seed;p.lastTime=motion.seconds();p.lastSun=localSun;p.lastRoughness=roughness;++p.opticalUpdates;
    }
    p.use(static_cast<GLuint>(previous));
}
void TerrainMaterials::begin(bool enabled) {
    if(!enabled) return;
    if(!impl_ || !impl_->program) {
        glColorMaterial(GL_FRONT_AND_BACK,GL_DIFFUSE);
        return;
    }
    auto& p=*impl_;glGetIntegerv(0x8B8D,&p.previousProgram);glGetIntegerv(0x84E0,&p.previousActive);
    p.active(0x84C0);glGetIntegerv(GL_TEXTURE_BINDING_2D,&p.previousTexture);glBindTexture(GL_TEXTURE_2D,p.texture);
    p.active(0x84C1);glGetIntegerv(GL_TEXTURE_BINDING_2D,&p.previousWetTexture);glBindTexture(GL_TEXTURE_2D,p.wetTexture);p.active(0x84C0);
    p.active(0x84C2);glGetIntegerv(GL_TEXTURE_BINDING_2D,&p.previousOptics);glBindTexture(GL_TEXTURE_2D,p.opticsTexture);
    p.active(0x84C3);glGetIntegerv(GL_TEXTURE_BINDING_2D,&p.previousCaustic);glBindTexture(GL_TEXTURE_2D,p.causticTexture);p.active(0x84C0);
    p.active(0x84C5);glGetIntegerv(GL_TEXTURE_BINDING_2D,&p.previousLandscape);glBindTexture(GL_TEXTURE_2D,p.landscapeTexture);
    p.active(0x84C4);glGetIntegerv(GL_TEXTURE_BINDING_2D,&p.previousBed);glBindTexture(GL_TEXTURE_2D,p.bedTexture);p.active(0x84C0);
    p.use(p.program);p.real(p.uniforms[6],glIsEnabled(GL_LIGHT0) ? 1.f : 0.f);p.real(p.uniforms[7],glIsEnabled(GL_LIGHT1) ? 1.f : 0.f);
    GLint fog=0;glGetIntegerv(GL_FOG_MODE,&fog);p.real(p.uniforms[8],!glIsEnabled(GL_FOG) ? 0.f : fog==GL_EXP ? 1.f : 2.f);
    p.real(p.uniforms[9],p.waterEnabled ? 1.f : 0.f);p.bound=true;
}
void TerrainMaterials::end() {
    if(!impl_ || !impl_->program) {glColorMaterial(GL_FRONT_AND_BACK,GL_AMBIENT_AND_DIFFUSE);return;}
    if(!impl_->bound) return;
    auto& p=*impl_;p.use(static_cast<GLuint>(p.previousProgram));p.active(0x84C1);glBindTexture(GL_TEXTURE_2D,static_cast<GLuint>(p.previousWetTexture));
    p.active(0x84C2);glBindTexture(GL_TEXTURE_2D,static_cast<GLuint>(p.previousOptics));p.active(0x84C3);glBindTexture(GL_TEXTURE_2D,static_cast<GLuint>(p.previousCaustic));
    p.active(0x84C5);glBindTexture(GL_TEXTURE_2D,static_cast<GLuint>(p.previousLandscape));
    p.active(0x84C4);glBindTexture(GL_TEXTURE_2D,static_cast<GLuint>(p.previousBed));
    p.active(0x84C0);glBindTexture(GL_TEXTURE_2D,static_cast<GLuint>(p.previousTexture));p.active(static_cast<GLenum>(p.previousActive));p.bound=false;
}
} // namespace planet
