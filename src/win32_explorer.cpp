#include "planet/win32_explorer.hpp"
#include "planet/surface_pick.hpp"
#include "planet/water_view.hpp"
#include <windows.h>
#include <GL/gl.h>

namespace planet {
namespace {
bool sameGeometry(const ExplorerPose& a,const ExplorerPose& b) {
    if(!a.visible || !b.visible) return false;
    const auto coincides=[](Vec3 x,Vec3 y){const auto d=x-y;return dot(d,d)<1e-12;};
    if(!coincides(a.torsoRight,b.torsoRight) || !coincides(a.torsoUp,b.torsoUp)) return false;
    const auto sameFrame=[&](const PropFrame& x,const PropFrame& y) {
        return coincides(x.origin,y.origin) && coincides(x.axis,y.axis) && coincides(x.across,y.across);
    };
    if(!sameFrame(a.gear.sword,b.gear.sword) || !sameFrame(a.gear.scabbard,b.gear.scabbard)) return false;
    for(int i=0;i<2;++i) {
        const auto& hand=a.hands[i];const auto& other=b.hands[i];
        if(!coincides(hand.forward,other.forward) || !coincides(hand.dorsal,other.dorsal) ||
           hand.curl!=other.curl || hand.spread!=other.spread || hand.grip!=other.grip) return false;
        const auto& f=a.boots[i];const auto& g=b.boots[i];
        if(!coincides(a.knee[i],b.knee[i]) || !coincides(a.hip[i],b.hip[i]) || !coincides(a.shoulder[i],b.shoulder[i]) ||
           !coincides(a.elbow[i],b.elbow[i]) || !coincides(a.wrist[i],b.wrist[i]) ||
           !coincides(f.sole,g.sole) || !coincides(f.forward,g.forward) || !coincides(f.normal,g.normal)) return false;
    }
    return true;
}
}
void ExplorerPainter::reset() {
    idleTime_=0;gait_.reset();pose_={};meshPose_={};vertices_.clear();casters_.clear();shadowVertices_.clear();
}
void ExplorerPainter::prepare(const BodyFrame& frame,double seconds,const BodySurface& surface,Vec3 origin,Vec3 east,Vec3 north,
                              Vec3 sceneUp,Vec3 sun,bool shadows) {
    if(frame.flying) {reset();return;}
    if(style_==BodyStyle::Opponent) {
        idleTime_+=seconds;
        pose_=standingOpponent(frame,idleTime_,surface);
    } else pose_=gait_.update(frame,seconds,surface);
    const auto right=normalized(cross(pose_.forward,pose_.up)),back=-pose_.forward;
    const auto local=[&](Vec3 p){return Vec3{dot(p,east),dot(p,sceneUp),dot(p,north)};};
    const auto x=local(right),y=local(pose_.up),z=local(back),t=local(pose_.origin-origin);
    matrix_={x.x,x.y,x.z,0, y.x,y.y,y.z,0, z.x,z.y,z.z,0, t.x,t.y,t.z,1};
    const bool changed=!sameGeometry(pose_,meshPose_);
    if(changed) {
        makeExplorerMesh(pose_,faces_,style_);vertices_.clear();casters_.clear();
        vertices_.reserve(3*faces_.size());casters_.reserve(faces_.size());
        bronzeStart_=0;
        for(const auto& f:faces_) {
            const auto& v=f.vertices;casters_.push_back({v[0].point,v[1].point,v[2].point});
            if(f.head && style_==BodyStyle::Explorer) continue;
            if(f.material!=BodyMaterial::Bronze) bronzeStart_+=3;
            for(const auto& point:v) {
                const auto p=point.point,n=point.normal;
                vertices_.push_back({f.color.r,f.color.g,f.color.b,1,static_cast<float>(n.x),static_cast<float>(n.y),static_cast<float>(n.z),
                    static_cast<float>(p.x),static_cast<float>(p.y),static_cast<float>(p.z)});
            }
        }
        meshPose_=pose_;
    }
    const Vec3 light{dot(sun,right),dot(sun,pose_.up),dot(sun,back)};
    if(!shadows) shadowVertices_.clear();
    else if(changed || shadowVertices_.empty() || length(light-shadowLight_)>.0005) {
        const auto volume=shadowVolume(casters_,light,150,.003);
        shadowVertices_.clear();shadowVertices_.reserve(3*volume.size());
        for(const auto& face:volume) for(auto p:{face.a,face.b,face.c})
            shadowVertices_.push_back({static_cast<float>(p.x),static_cast<float>(p.y),static_cast<float>(p.z)});
        shadowLight_=light;
    }
}
void ExplorerPainter::pickOpponent(SurfaceRay& ray) const {
    if(style_!=BodyStyle::Opponent) return;
    const auto column=[&](std::size_t i){return Vec3{matrix_[i],matrix_[i+1],matrix_[i+2]};};
    ray.opponent(casters_,column(12),column(0),column(4),column(8));
}
void ExplorerPainter::draw() const {drawWithColors(nullptr);}
void ExplorerPainter::drawWithColors(const std::array<float,4>* colors) const {
    if(vertices_.empty()) return;
    glPushAttrib(GL_ENABLE_BIT|GL_LIGHTING_BIT|GL_POLYGON_BIT|GL_CURRENT_BIT);
    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);glPushMatrix();glMultMatrixd(matrix_.data());
    glDisable(GL_TEXTURE_2D);glDisable(GL_POLYGON_OFFSET_FILL);glEnable(GL_CULL_FACE);glCullFace(GL_BACK);
    glEnable(GL_COLOR_MATERIAL);glColorMaterial(GL_FRONT_AND_BACK,GL_AMBIENT_AND_DIFFUSE);
    glInterleavedArrays(GL_C4F_N3F_V3F,sizeof(Vertex),vertices_.data());
    if(colors) glColorPointer(4,GL_FLOAT,0,colors);
    glDrawArrays(GL_TRIANGLES,0,static_cast<GLsizei>(bronzeStart_));
    // Only the last batch is metal. Use the current daylight for the moving
    // highlight so it also vanishes in the shadow pass and fades at night.
    GLfloat daylight[4];
    glGetLightfv(GL_LIGHT0,GL_DIFFUSE,daylight);
    glLightfv(GL_LIGHT0,GL_SPECULAR,daylight);
    glLightModeli(GL_LIGHT_MODEL_LOCAL_VIEWER,GL_TRUE);
    constexpr GLfloat gold[]{.86f,.64f,.36f,1.f};
    glMaterialfv(GL_FRONT_AND_BACK,GL_SPECULAR,gold);
    glMaterialf(GL_FRONT_AND_BACK,GL_SHININESS,32);
    glDrawArrays(GL_TRIANGLES,static_cast<GLint>(bronzeStart_),static_cast<GLsizei>(vertices_.size()-bronzeStart_));
    glPopMatrix();glPopClientAttrib();glPopAttrib();
}
// The water pass uses the bottom as the optical endpoint. At pixels whose
// visible solid is a limb, shorten that path to the limb and retain the
// surface contribution. Equal depth also preserves shoreline and object occlusion.
void ExplorerPainter::drawThroughWater(Vec3 eye,double level,double depth,double sediment,bool shadows) {
    if(vertices_.empty()) return;
    const auto relative=eye-pose_.origin;
    const Vec3 localEye{dot(relative,cross(pose_.forward,pose_.up)),dot(relative,pose_.up),-dot(relative,pose_.forward)};
    if(localEye.y<=level) return;
    transmitted_.resize(vertices_.size());
    const double turbidity=1+std::min(6.,std::max(0.,sediment)*.09);
    for(std::size_t i=0;i<vertices_.size();++i) {
        const auto& v=vertices_[i];const auto ray=localEye-Vec3{v.x,v.y,v.z};
        const double cover=level-v.y;double restore=0;
        if(cover>0) {
            const double cosine=clamp(ray.y/std::max(.001,length(ray)),.01,1.);
            const double fresnel=.02+.98*std::pow(1-cosine,5);
            const double bed=std::min(.98,openWaterOpacity(depth,fresnel));
            const double arm=std::min(.98,openWaterOpacity(turbidity*cover/cosine,fresnel));
            restore=std::max(0.,1-arm/bed)*smoothstep(0,.035,cover);
        }
        transmitted_[i]={v.r,v.g,v.b,static_cast<float>(restore)};
    }
    glPushAttrib(GL_ENABLE_BIT|GL_DEPTH_BUFFER_BIT|GL_COLOR_BUFFER_BIT|GL_STENCIL_BUFFER_BIT);
    glDepthFunc(GL_EQUAL);glDepthMask(GL_FALSE);glEnable(GL_LIGHTING);
    glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    if(shadows) {
        glEnable(GL_STENCIL_TEST);glStencilMask(0);glStencilOp(GL_KEEP,GL_KEEP,GL_KEEP);
        glStencilFunc(GL_EQUAL,0,255);
    }
    drawWithColors(transmitted_.data());
    if(shadows) {
        glStencilFunc(GL_NOTEQUAL,0,255);glDisable(GL_LIGHT0);
        drawWithColors(transmitted_.data());
    }
    glPopAttrib();
}
void ExplorerPainter::cast() const {
    if(shadowVertices_.empty()) return;
    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);glPushMatrix();glMultMatrixd(matrix_.data());
    glInterleavedArrays(GL_V3F,0,shadowVertices_.data());
    glDrawArrays(GL_TRIANGLES,0,static_cast<GLsizei>(shadowVertices_.size()));
    glPopMatrix();glPopClientAttrib();
}
}
