#include "stone_shading.hpp"
#include "planet/math.hpp"
#include <windows.h>
#include <GL/gl.h>
#include <array>
#include <vector>

namespace planet {
const char* const stoneVertexShader=R"GLSL(#version 120
uniform float sunEnabled,lampEnabled;
varying vec3 illumination,field;
varying vec4 surface;
varying float bed,fogDepth;
void main() {
    gl_Position=ftransform();
    vec3 eye=(gl_ModelViewMatrix*gl_Vertex).xyz;
    vec3 n=normalize(gl_NormalMatrix*gl_Normal);
    illumination=gl_LightModel.ambient.rgb+sunEnabled*gl_LightSource[0].diffuse.rgb*
        max(dot(n,normalize(gl_LightSource[0].position.xyz)),0.0);
    if(lampEnabled>0.5) {
        vec3 delta=gl_LightSource[1].position.xyz-eye;
        float d=length(delta);
        illumination+=gl_LightSource[1].diffuse.rgb*max(dot(n,normalize(delta)),0.0)/
            (1.0+gl_LightSource[1].linearAttenuation*d+gl_LightSource[1].quadraticAttenuation*d*d);
    }
    field=gl_MultiTexCoord0.xyz;bed=gl_MultiTexCoord0.w;surface=gl_MultiTexCoord1;
    gl_FrontColor=gl_Color;gl_BackColor=gl_Color;fogDepth=abs(eye.z);
}
)GLSL";
const char* const stoneFragmentShader=R"GLSL(#version 120
uniform sampler2D grain;
uniform float fogMode,wire;
varying vec3 illumination,field;
varying vec4 surface;
varying float bed,fogDepth;
void main() {
    // All three projections sample a seamless, mipmapped mineral field.
    vec3 a=abs(cross(dFdx(field),dFdy(field)));
    a/=max(max(a.x,a.y),max(a.z,0.000000001));a*=a;a/=max(dot(a,vec3(1.0)),0.00001);
    vec3 q=field*.78;
    vec4 tex=a.x*texture2D(grain,q.zy)+a.y*texture2D(grain,q.xz)+a.z*texture2D(grain,q.xy);
    float grit=tex.r,cloud=tex.a,kind=surface.z;
    vec3 rock=gl_Color.rgb*(.45+.84*grit+.20*cloud);
    float crystalline=1.0-step(.45,abs(kind-2.0))*step(.45,abs(kind-1.0));
    rock*=1.0-.36*crystalline*(1.0-smoothstep(.25,.44,tex.g));
    rock+=vec3(.19,.168,.145)*crystalline*smoothstep(.58,.78,tex.g);
    float layered=step(2.5,kind)*(1.0-step(5.5,kind));
    float phase=bed*(kind>4.5 ? 43.0 : 20.0)+3.6*cloud+1.6*grit;
    float band=cos(phase),resolvable=1.0-smoothstep(.35,2.9,fwidth(phase));
    rock*=1.0+layered*resolvable*(.10*band-.16*smoothstep(.80,.98,band));
    // Occasional pale mineral seams pinch out as the host rock changes.
    float vein=abs(sin(bed*4.6+3.1*cloud+1.8*tex.r));
    rock+=vec3(.13,.135,.12)*(1.0-smoothstep(.018,.11,vein))*smoothstep(.41,.70,cloud)*resolvable;
    float joint=bed*1.72-.85*field.x+.29*field.z+.095*(cloud-.5);
    float slit=abs(fract(joint+.5)-.5);
    float fracture=(1.0-smoothstep(.003,.018,slit))*smoothstep(.45,.69,cloud)*
        (1.0-smoothstep(.014,.075,fwidth(joint)));
    rock*=1.0-.48*fracture;
    float m=smoothstep(.25,.55,surface.x+.50*(cloud-.5)+.39*(grit-.62));
    vec3 moss=mix(vec3(.095,.143,.055),vec3(.38,.47,.147),clamp(.19+1.37*cloud+.92*(grit-.65),0.0,1.0));
    moss*=.86+.37*tex.b;
    vec3 albedo=mix(rock,moss,m);
    albedo=mix(albedo,vec3(.88,.93,.97),surface.y);
    vec3 lit=wire>1.5 ? vec3(.12,.64,.78) : (wire>.5 ? vec3(.018,.030,.065) : albedo)*illumination;
    float d=fogDepth*gl_Fog.density;
    float fog=fogMode<.5 ? 1.0 : exp(fogMode<1.5 ? -d : -d*d);
    gl_FragColor=vec4(mix(gl_Fog.color.rgb,lit,clamp(fog,0.0,1.0)),1.0);
}
)GLSL";
unsigned uploadStoneGrain(bool packed) {
    constexpr int size=256;
    using Pixel=std::array<unsigned char,4>;
    std::vector<Pixel> pixels(size*size);
    const auto field=[](double x,double y,int cells,unsigned seed) {
        x*=cells;y*=cells;
        const int ix=static_cast<int>(std::floor(x)),iy=static_cast<int>(std::floor(y));
        const auto at=[&](int i,int j){return randomUnit(seed+static_cast<unsigned>((j%cells)*cells+i%cells));};
        const double u=smoothstep(0.,1.,x-ix),v=smoothstep(0.,1.,y-iy);
        return mix(mix(at(ix,iy),at(ix+1,iy),u),mix(at(ix,iy+1),at(ix+1,iy+1),u),v);
    };
    for(int y=0;y<size;++y) for(int x=0;x<size;++x) {
        const double u=(x+.5)/size,v=(y+.5)/size;
        const double broad=field(u,v,5,171),patch=field(u,v,14,528);
        const double grains=field(u,v,59,108),dust=field(u,v,119,801);
        const double light=.49+.23*patch+.16*dust+.22*smoothstep(.56,.82,grains)-.22*(1-smoothstep(.19,.42,grains));
        const auto byte=[](double c){return static_cast<unsigned char>(std::lround(255*clamp(c,0.,1.)));};
        const auto g=byte(light);
        if(!packed) {pixels[y*size+x]={g,g,g,255};continue;}
        // Flat-sided feldspar and mica grains interlock at a few millimetres.
        constexpr int cells=82;
        const double gx=u*cells,gy=v*cells;const int cx=static_cast<int>(gx),cy=static_cast<int>(gy);
        double nearest=10,crystal=.5;
        for(int j=cy-1;j<=cy+1;++j) for(int i=cx-1;i<=cx+1;++i) {
            const auto key=static_cast<unsigned>(((j+cells)%cells)*cells+(i+cells)%cells);
            const double dx=i+.14+.72*randomUnit(key+714)-gx,dy=j+.14+.72*randomUnit(key+9193)-gy;
            const double d=dx*dx+dy*dy;
            if(d<nearest) {nearest=d;crystal=randomUnit(key+63490);}
        }
        const double tuft=.50*field(u,v,38,295)+.36*dust+.14*grains;
        pixels[y*size+x]={g,byte(crystal),byte(tuft),byte(.58*broad+.30*patch+.12*dust)};
    }
    GLuint name=0;glGenTextures(1,&name);glPushAttrib(GL_TEXTURE_BIT);glBindTexture(GL_TEXTURE_2D,name);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
    GLint limit=0;glGetIntegerv(GL_MAX_TEXTURE_SIZE,&limit);
    for(int width=size,level=0;;width/=2) {
        if(width<=limit) glTexImage2D(GL_TEXTURE_2D,level++,GL_RGBA,width,width,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        if(width==1) break;
        for(int y=0;y<width/2;++y) for(int x=0;x<width/2;++x) {
            const int i=2*y*width+2*x;Pixel filtered{};
            for(unsigned c=0;c<4;++c) filtered[c]=static_cast<unsigned char>((pixels[i][c]+pixels[i+1][c]+pixels[i+width][c]+pixels[i+width+1][c]+2)/4);
            pixels[y*(width/2)+x]=filtered;
        }
    }
    glPopAttrib();return name;
}
} // namespace planet
