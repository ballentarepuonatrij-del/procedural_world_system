#pragma once
#include "planet/shadows.hpp"
#include <optional>

namespace planet {
// Vertical intersections with the displayed land and cave-floor triangles.
// The closest layer to the walker's elevation distinguishes a roof from its floor.
class FootingSurface {
public:
    void add(Vec3 a,Vec3 b,Vec3 c);
    std::optional<double> height(Vec3 local) const;
private:
    static constexpr int count=16,cell=8;
    std::array<std::vector<Triangle>,count*count> bins_;
};
}
