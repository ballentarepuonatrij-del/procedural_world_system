#pragma once
#include "planet/explorer_body.hpp"
#include "planet/shadows.hpp"

namespace planet {
class SurfaceRay;
class ExplorerPainter {
public:
    explicit ExplorerPainter(BodyStyle style=BodyStyle::Explorer) : style_(style) {}
    void reset();
    void prepare(const BodyFrame& frame,double seconds,const BodySurface& surface,Vec3 origin,Vec3 east,Vec3 north,
                 Vec3 sceneUp,Vec3 sun,bool shadows);
    void draw() const;
    void pickOpponent(SurfaceRay& ray) const;
    void cast() const;
    void drawThroughWater(Vec3 eye,double level,double depth,double sediment,bool shadows);
    std::size_t triangles() const {return vertices_.size()/3;}
    std::size_t shadowTriangles() const {return shadowVertices_.size()/3;}
    const ExplorerPose& pose() const {return pose_;}
private:
    void drawWithColors(const std::array<float,4>* colors) const;
    struct Vertex {float r,g,b,a,nx,ny,nz,x,y,z;};
    BodyStyle style_;
    double idleTime_=0;
    ExplorerGait gait_;
    ExplorerPose pose_{},meshPose_{};
    std::array<double,16> matrix_{};
    std::vector<BodyFace> faces_;
    std::vector<Vertex> vertices_;
    std::size_t bronzeStart_=0;
    std::vector<std::array<float,4>> transmitted_;
    std::vector<Triangle> casters_;
    std::vector<std::array<float,3>> shadowVertices_;
    Vec3 shadowLight_{};
};
}
