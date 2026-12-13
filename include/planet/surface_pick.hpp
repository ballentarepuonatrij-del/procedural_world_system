#pragma once
#include "planet/shadows.hpp"
#include <optional>
#include <vector>

namespace planet {
// A local visual measurement, independent of navigation and character actions.
enum class SurfaceKind { Terrain, Snow, Cave, Stone, Wood, Animal, Opponent, Water, Ice };
const char* surfaceName(SurfaceKind kind);
struct SurfaceHit {
    SurfaceKind kind;
    std::uint64_t id;
    double distance;
    Vec3 point,normal;
    SurfaceHit transformed(Vec3 origin,Vec3 x,Vec3 y,Vec3 z) const;
};

class SurfaceRay {
public:
    static constexpr double range=32;
    SurfaceRay()=default;
    SurfaceRay(Vec3 eye,Vec3 forward,double nearPlane);
    const std::optional<SurfaceHit>& closest() const {return hit_;}
    bool intersects(Vec3 low,Vec3 high) const;
    void consider(Vec3 a,Vec3 b,Vec3 c,SurfaceKind kind,std::uint64_t id=0,Vec3 iceCover={});
    void opponent(std::span<const Triangle> faces,Vec3 origin,Vec3 x,Vec3 y,Vec3 z);
private:
    Vec3 eye_,direction_,low_,high_;
    double near_=0,far_=0;
    std::optional<SurfaceHit> hit_;
    void shorten(double distance);
};

// Keep only nearby opaque geometry. Each small, contiguous batch has a
// conservative bound so a frame only visits triangles near the centre ray.
class PickMesh {
public:
    void add(Vec3 a,Vec3 b,Vec3 c,SurfaceKind kind,std::uint64_t id=0,int slot=-1,Vec3 weights={});
    void query(SurfaceRay& ray,std::span<const Vec3> bends={}) const;
private:
    struct Face {Vec3 a,b,c;std::array<float,3> weights;};
    struct Batch {
        Vec3 low,high;
        std::size_t first,count;
        SurfaceKind kind;
        std::uint64_t id;
        int slot;
        double weight;
    };
    std::vector<Face> faces_;
    std::vector<Batch> batches_;
};
} // namespace planet
