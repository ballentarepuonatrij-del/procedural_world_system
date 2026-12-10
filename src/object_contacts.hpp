#pragma once
#include "planet/stones.hpp"

namespace planet {
// Nearby static solids in metres. Only the local cache owns triangles.
class ObjectContacts {
public:
    ObjectContacts(const World& world,const Hydrology* water,std::span<const SurfaceObject> objects,Vec3 observer);
    Vec3 constrain(Vec3 up,Vec3 travel,double feet,double bodyHeight,bool stepping) const;
    std::optional<double> support(Vec3 up,double ceiling) const;
    static constexpr double stepHeight=.36;
private:
    struct Face {
        Triangle triangle;
        Vec3 normal,low,high;
    };
    struct Stone {
        Vec3 up,east,south;
        double base,scale,extent=0;
        std::vector<Face> faces;
        static constexpr int grid=8;
        std::array<std::vector<unsigned short>,grid*grid> columns;
        int cell(double coordinate) const;
        Vec3 local(Vec3 direction) const;
        const Face* top(Vec3 p,double& height) const;
    };
    struct Trunk {Vec3 up;double base,height,radius;};
    std::vector<Stone> stones_;
    std::vector<Trunk> trunks_;
    double radius_;
};
} // namespace planet
