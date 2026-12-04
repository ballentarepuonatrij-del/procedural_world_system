#include "planet/rivers.hpp"

namespace planet {
double riverWidth(double discharge) {
    // Alluvial trunk rivers widen into floodplains as tributaries add discharge.
    return std::max(1.2,4.5*std::pow(discharge,.45))*(1+1.50*smoothstep(500.,6500.,discharge));
}
RiverProfile riverProfile(const RiverPoint& p) {
    RiverProfile section;
    // The outer bank erodes on a bend. Cohesive and crystalline banks retain steeper faces.
    const double right=clamp(.06+.80*p.rightRock+.24*p.bend,0.,1.);
    const double left=clamp(.06+.80*p.leftRock-.24*p.bend,0.,1.);
    section.rightRun=mix(.37,.055,right);section.leftRun=mix(.37,.055,left);
    section.rightGrade=mix(.065,1.45,right*right);section.leftGrade=mix(.065,1.45,left*left);
    const double shelfRight=-.5+section.rightRun,shelfLeft=.5-section.leftRun;
    section.barCenter=mix(shelfRight,shelfLeft,.5+p.barStation);
    section.barRadius=std::min(p.barRadius,.94*std::min(section.barCenter-shelfRight,shelfLeft-section.barCenter));
    section.barStrength=p.barStrength;
    section.dryHalf=p.barStrength>1 ? section.barRadius*(1-1/p.barStrength) : 0;
    // Integral of the two shoreline ramps and submerged part of the triangular bar.
    const double displaced=section.barRadius*(p.barStrength>1 ? 2-1/p.barStrength : p.barStrength);
    const double area=1-.5*(section.leftRun+section.rightRun)-displaced;
    section.depth=.8*p.depth/area;
    return section;
}
double RiverProfile::bedOffset(double x) const {
    const double bank=x<0 ? smoothstep(0,rightRun,x+.5) : smoothstep(0,leftRun,.5-x);
    const double bar=barRadius>0 ? barStrength*std::max(0.,1-std::abs(x-barCenter)/barRadius) : 0.;
    const double h=bar-bank;
    // A low sediment crest can emerge between two deep navigable channels.
    return h*(h>0 ? std::min(depth,7.) : depth);
}
double RiverProfile::armEdge(double side) const {
    return barCenter*smoothstep(0.,1.,barStrength)+side*dryHalf;
}
double RiverProfile::streamline(double fraction) const {
    const double side=fraction<0 ? -1. : 1.;
    return mix(armEdge(side),side*.5,2*std::abs(fraction));
}
std::array<double,8> RiverProfile::waterKnots() const {
    return {-.5,-.5+rightRun,barCenter-barRadius,barCenter-dryHalf,
             barCenter+dryHalf,barCenter+barRadius,.5-leftRun,.5};
}
std::vector<RiverStrip> RiverNetwork::waterStrips(Vec3 anchor,const std::vector<std::pair<std::size_t,std::size_t>>& segments) const {
    std::vector<RiverStrip> strips;
    const auto eastAxis=east(anchor),southAxis=-north(anchor);const double radius=base_.config().radius;
    const auto local=[&](Vec3 up,double height) {
        const auto v=(up-anchor)*radius+up*height;
        return Vec3{dot(v,eastAxis),dot(v,anchor),dot(v,southAxis)};
    };
    for(const auto& [r,j]:segments) {
        const auto& a=reaches_[r].points[j];const auto& b=reaches_[r].points[j+1];
        const double ds=b.along-a.along,w=std::max(a.width,b.width);
        const double limit=clamp(w*38.,2200.,12500.);
        const auto axis=normalized(b.up-a.up);
        const double station=dot(anchor-a.up,axis)*radius;
        const double pad=1.2*std::max(a.amplitude,b.amplitude)+w*.5;
        if(length(anchor-normalized(a.up+axis*(clamp(station,0.,ds)/radius)))*radius>limit+pad) continue;
        const double start=clamp(station-limit-pad,0.,ds),end=clamp(station+limit+pad,0.,ds);
        if(end<=start) continue;
        // A common knot layout on wide reaches pinches the two arms together at island tips.
        const unsigned columnCount=w>=100 ? 8U : 4U;
        RiverStrip strip;strip.columns=columnCount;
        const auto flush=[&]() {
            if(strip.rows.size()<2) return;
            Vec3 low=strip.rows.front().vertices[0].base,high=low;
            for(const auto& line:strip.rows) for(unsigned k=0;k<columnCount;++k) {
                const auto p=line.vertices[k].base;
                low={std::min(low.x,p.x),std::min(low.y,p.y),std::min(low.z,p.z)};
                high={std::max(high.x,p.x),std::max(high.y,p.y),std::max(high.z,p.z)};
            }
            strip.center=(high+low)*.5;strip.radius=length(high-low)*.5+3; // includes ice freeboard
            auto last=strip.rows.back();strips.push_back(std::move(strip));
            strip={};strip.columns=columnCount;strip.rows.push_back(last);
        };
        for(double at=start;;) {
            const auto p=point(r,j,at/ds);
            if(p.level<=base_.config().seaLevel+.02) {flush();break;}
            const auto profile=riverProfile(p);const auto knots=profile.waterKnots();
            RiverWaterRow line;line.along=p.along;line.level=p.level;line.speed=p.discharge/(.8*p.width*p.depth);
            for(unsigned k=0;k<columnCount;++k) {
                const double x=knots[columnCount==4 && k>=2 ? k+4 : k];
                const auto up=normalized(p.up+p.left*(x*p.width/radius));
                line.vertices[k]={up,local(up,p.level+.008),x*p.width,std::max(0.,-profile.bedOffset(x))};
            }
            strip.rows.push_back(line);
            if(at>=end) {flush();break;}
            if(strip.rows.size()==25) flush();
            const double range=length(p.up-anchor)*radius;
            const double spacing=clamp(1.3+.16*p.width+.012*range,1.5,clamp(4+.65*p.width,5.,95.));
            at=std::min(end,at+spacing);
        }
    }
    return strips;
}

}
