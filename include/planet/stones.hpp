#pragma once
#include "planet/shadows.hpp"

namespace planet {
constexpr double stonePileReach=10; // maximum offset of a satellite centre, metres
double mossSuitability(const Sample& habitat);
void placeFieldstones(const World& world,SurfaceObject anchor,const Sample& habitat,double dx,double dy,
                      Vec3 query,double range,std::vector<SurfaceObject>& result);

enum class StoneVisit { Pile, Moss, Dry };
std::optional<StoneVisit> stoneVisit(std::string_view name);
struct StoneObservation {Vec3 position;SurfaceObject target;unsigned members;};
StoneObservation findFieldstone(const World& world,StoneVisit visit);

enum class StoneLod { Far, Middle, Near };
StoneLod stoneLod(double radius,double distance);
struct StoneVertex {
    Vec3 position,normal;
    Color rock;
    Vec3 grain; // metres in the stone's frame, with a seeded texture origin
    float bed,moss,snow;
    Rock lithology;
};
Color stoneSurfaceColor(const StoneVertex& v);
void appendStoneMesh(const SurfaceObject& stone,Vec3 base,Vec3 up,Vec3 eastAxis,StoneLod lod,double snow,
                     std::vector<StoneVertex>& vertices,std::vector<Triangle>* shadows=nullptr,Vec3 supportNormal={});
} // namespace planet
