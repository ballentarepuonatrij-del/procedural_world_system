#pragma once
#include "planet/shadows.hpp"
#include <optional>

namespace planet {
// Vertical intersections with the displayed land and cave-floor triangles.
// The closest layer to the walker's elevation distinguishes a roof from its floor.
struct FootingHit {
    double top=0,snowSink=0;
    double support() const {return top-snowSink;}
};
class FootingSurface {
public:
    void add(Vec3 a,Vec3 b,Vec3 c,Vec3 snowDepths={});
    std::optional<FootingHit> sample(Vec3 local) const;
    std::optional<double> height(Vec3 local) const;
private:
    static constexpr int count=16,cell=8;
    struct Face {Vec3 a,b,c,snow;};
    std::array<std::vector<Face>,count*count> bins_;
};
}
