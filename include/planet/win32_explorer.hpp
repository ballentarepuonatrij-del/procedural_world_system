#pragma once
#include "planet/explorer_body.hpp"
#include "planet/shadows.hpp"

namespace planet {
class ExplorerPainter {
public:
    void reset();
    void prepare(const BodyFrame& frame,double seconds,const BodySurface& surface,Vec3 origin,Vec3 east,Vec3 north,
                 Vec3 sceneUp,Vec3 sun,bool shadows);
    void draw() const;
    void cast() const;
    std::size_t triangles() const {return vertices_.size()/3;}
    std::size_t shadowTriangles() const {return shadowVertices_.size()/3;}
    const ExplorerPose& pose() const {return pose_;}
private:
    struct Vertex {float r,g,b,a,nx,ny,nz,x,y,z;};
    ExplorerGait gait_;
    ExplorerPose pose_{},meshPose_{};
    std::array<double,16> matrix_{};
    std::vector<BodyFace> faces_;
    std::vector<Vertex> vertices_;
    std::vector<Triangle> casters_;
    std::vector<std::array<float,3>> shadowVertices_;
    Vec3 shadowLight_{};
};
}
