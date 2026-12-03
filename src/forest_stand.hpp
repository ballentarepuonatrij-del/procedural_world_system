#pragma once
#include "planet/surface_detail.hpp"

namespace planet {
struct ForestCandidate {
    SurfaceObject site;
    bool woodland, companion=false, retained=true;
};
// A contributing crown can itself lose a spacing contest with a root just beyond it.
constexpr double crownReach=14.,rootSpacing=2.8,seedReach=9.;
double forestClosure(const Noise& patches,Vec3 up,double radius);
void addForestCohort(const World& world,const SurfaceObject& parent,double closure,bool flowering,
                     std::vector<ForestCandidate>& sites);
void resolveForestCrowns(std::vector<ForestCandidate>& sites,Vec3 center,double extent,double radius);
}
