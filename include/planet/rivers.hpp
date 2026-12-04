#pragma once
#include "planet/model.hpp"
#include <vector>
#include <unordered_map>

namespace planet {
struct RiverSection { double width{},depth{},speed{}; };
RiverSection riverSection(double discharge,double slope,double roughness=.035);
enum class RiverKind { Stream, River, Major, Small, Great, Island };
double riverWidth(double discharge);
// Include the roughly 100 m channels visited as major rivers.
inline constexpr double globeRiverDischarge=800;
std::optional<RiverKind> riverKind(std::string_view name);
struct DrainageNode {
    Vec3 up{};
    double elevation{},filled{},area{},runoff{},discharge{},distance{},level{};
    int downstream=-1;
    bool ocean=false;
};
struct RiverPoint {
    Vec3 up{},left{};
    double level{},discharge{},width{},depth{},along{};
    double phase{},phaseRate{},amplitude{},amplitudeRate{},leftRock{},rightRock{},bend{};
    double barStation{},barRadius{},barStrength{}; // transverse fractions, relative mound height
};
struct RiverReach {
    std::size_t node{};
    std::vector<RiverPoint> points;
    // Inclusive vertex ranges of exposed freshwater along the drainage route.
    std::vector<std::pair<std::size_t,std::size_t>> surface;
    std::uint64_t seed{};
    double offsetPhase{},islandSpacing{};
    double mouth=std::numeric_limits<double>::infinity();
};
// Fractions run from -0.5 on the right bank to +0.5 on the left looking downstream.
struct RiverProfile {
    double rightRun{},leftRun{},rightGrade{},leftGrade{},depth{};
    double barCenter{},barRadius{},barStrength{},dryHalf{};
    double bedOffset(double fraction) const;
    double armEdge(double side) const;
    double streamline(double fraction) const;
    std::array<double,8> waterKnots() const;
};
RiverProfile riverProfile(const RiverPoint& point);
struct RiverMapLine {std::vector<Vec3> points;double discharge{};};
struct RiverWaterVertex {Vec3 up,base;double lateral{},depth{};};
struct RiverWaterRow {std::array<RiverWaterVertex,8> vertices{};double along{},level{},speed{};};
struct RiverStrip {std::vector<RiverWaterRow> rows;unsigned columns{};Vec3 center;double radius{};};
struct RiverSample {
    bool channel=false,wet=false;
    Vec3 center{},downstream{};
    double distance{},lateral{},level{},bed{},depth{},width{},discharge{},speed{},along{},slope{};
    bool island=false;
    double bankGrade{};
    Vec3 current{};
};
struct RiverSite { Vec3 bank{},center{},downstream{};double width{},discharge{};Vec3 island{}; };
// A reference-climate drainage atlas, not a time-dependent continental flood solver.
class RiverNetwork {
public:
    static constexpr int columns=128,rows=64;
    explicit RiverNetwork(const World& world);
    RiverSample sample(Vec3 up,double naturalHeight=std::numeric_limits<double>::quiet_NaN()) const;
    Vec3 oceanCurrent(Vec3 up,double belowSurface=0) const;
    RiverSite find(RiverKind kind,Vec3 near) const;
    std::vector<RiverMapLine> mapLines(bool majorOnly) const;
    const std::vector<DrainageNode>& nodes() const { return nodes_; }
    const std::vector<RiverReach>& reaches() const { return reaches_; }
    double runoff() const { return totalRunoff_; }
    double oceanDischarge() const { return oceanDischarge_; }
    double circulationResidual() const { return circulationResidual_; }
    std::vector<std::pair<std::size_t,std::size_t>> nearby(Vec3 up,double radius) const;
    std::vector<RiverStrip> waterStrips(Vec3 anchor,const std::vector<std::pair<std::size_t,std::size_t>>& segments) const;
    RiverPoint point(std::size_t reach,std::size_t segment,double t) const;
private:
    struct Segment { std::size_t reach{},point{}; };
    static constexpr int binsX=2048,binsY=1024;
    std::array<int,2> bin(Vec3 p) const;
    std::vector<std::size_t> candidates(Vec3 up,double radius) const;
    void indexSurface(std::size_t reach);
    double surfaceMargin(Vec3 up,double elevation) const;
    void buildCirculation();
    World base_;
    std::vector<DrainageNode> nodes_;
    std::vector<RiverReach> reaches_;
    std::vector<Segment> segments_;
    std::unordered_map<int,std::vector<std::size_t>> buckets_;
    std::vector<double> streamfunction_;
    double totalRunoff_=0,oceanDischarge_=0,circulationResidual_=0,maximumWidth_=0;
    std::uint64_t cacheIdentity_=0;
};
} // namespace planet
