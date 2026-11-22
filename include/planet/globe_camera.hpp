#pragma once
#include "planet/math.hpp"
#include <optional>

namespace planet {
enum class WeatherLayer { Clouds, Pressure, Wind, Rivers, Currents, Off, Geology, Count };
inline const char* weatherLayerName(WeatherLayer layer) {
    switch(layer) { case WeatherLayer::Clouds:return "clouds";case WeatherLayer::Pressure:return "pressure";case WeatherLayer::Wind:return "wind";case WeatherLayer::Rivers:return "rivers";case WeatherLayer::Currents:return "currents";case WeatherLayer::Geology:return "geology";default:return "off"; }
}
// Unit-sphere camera; renderer and cursor picking share the projection.
struct GlobeCamera {
    static constexpr double distance=3.25,fov=radians(44);
    Vec3 outward{1,0,0},up{0,1,0};
    void center(Vec3 observer);
    void drag(double dx,double dy);
    Vec3 right() const { return normalized(cross(-outward,up)); }
    std::optional<Vec3> pick(double x,double y,int width,int height) const;
};
} // namespace planet
