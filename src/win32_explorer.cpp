#include "planet/win32_explorer.hpp"
#include <windows.h>
#include <GL/gl.h>

namespace planet {
namespace {
bool sameGeometry(const ExplorerPose& a,const ExplorerPose& b) {
    if(!a.visible || !b.visible) return false;
    const auto coincides=[](Vec3 x,Vec3 y){const auto d=x-y;return dot(d,d)<1e-12;};
    for(int i=0;i<2;++i) {
        const auto& f=a.boots[i];const auto& g=b.boots[i];
        if(!coincides(a.knee[i],b.knee[i]) || !coincides(a.hip[i],b.hip[i]) || !coincides(a.shoulder[i],b.shoulder[i]) ||
           !coincides(a.elbow[i],b.elbow[i]) || !coincides(a.wrist[i],b.wrist[i]) ||
           !coincides(f.sole,g.sole) || !coincides(f.forward,g.forward) || !coincides(f.normal,g.normal)) return false;
    }
    return true;
}
}
void ExplorerPainter::reset() {
    gait_.reset();pose_={};meshPose_={};vertices_.clear();casters_.clear();shadowVertices_.clear();
}
void ExplorerPainter::prepare(const BodyFrame& frame,double seconds,const BodySurface& surface,Vec3 origin,Vec3 east,Vec3 north,
                              Vec3 sceneUp,Vec3 sun,bool shadows) {
    if(frame.flying) {reset();return;}
    pose_=gait_.update(frame,seconds,surface);
    const auto right=normalized(cross(pose_.forward,pose_.up)),back=-pose_.forward;
    const auto local=[&](Vec3 p){return Vec3{dot(p,east),dot(p,sceneUp),dot(p,north)};};
    const auto x=local(right),y=local(pose_.up),z=local(back),t=local(pose_.origin-origin);
    matrix_={x.x,x.y,x.z,0, y.x,y.y,y.z,0, z.x,z.y,z.z,0, t.x,t.y,t.z,1};
    const bool changed=!sameGeometry(pose_,meshPose_);
    if(changed) {
        makeExplorerMesh(pose_,faces_);vertices_.clear();casters_.clear();
        vertices_.reserve(3*faces_.size());casters_.reserve(faces_.size());
        for(const auto& f:faces_) {
            const auto& v=f.vertices;casters_.push_back({v[0].point,v[1].point,v[2].point});
            if(f.head) continue;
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
void ExplorerPainter::draw() const {
    if(vertices_.empty()) return;
    glPushAttrib(GL_ENABLE_BIT|GL_LIGHTING_BIT|GL_POLYGON_BIT|GL_CURRENT_BIT);
    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);glPushMatrix();glMultMatrixd(matrix_.data());
    glDisable(GL_TEXTURE_2D);glDisable(GL_POLYGON_OFFSET_FILL);glEnable(GL_CULL_FACE);glCullFace(GL_BACK);
    glEnable(GL_COLOR_MATERIAL);glColorMaterial(GL_FRONT_AND_BACK,GL_AMBIENT_AND_DIFFUSE);
    glInterleavedArrays(GL_C4F_N3F_V3F,sizeof(Vertex),vertices_.data());
    glDrawArrays(GL_TRIANGLES,0,static_cast<GLsizei>(vertices_.size()));
    glPopMatrix();glPopClientAttrib();glPopAttrib();
}
void ExplorerPainter::cast() const {
    if(shadowVertices_.empty()) return;
    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);glPushMatrix();glMultMatrixd(matrix_.data());
    glInterleavedArrays(GL_V3F,0,shadowVertices_.data());
    glDrawArrays(GL_TRIANGLES,0,static_cast<GLsizei>(shadowVertices_.size()));
    glPopMatrix();glPopClientAttrib();
}
}
