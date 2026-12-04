#include "planet/rivers.hpp"
#include <queue>
#include <numeric>
#include <stdexcept>
#include <atomic>

namespace planet {
namespace {
constexpr double minimumSlope=2e-5;
int wrap(int x,int n) {return (x%n+n)%n;}
double distance(Vec3 a,Vec3 b,double radius) {return length(a-b)*radius;}
RiverPoint interpolate(const RiverPoint& a,const RiverPoint& b,double t) {
    RiverPoint p;p.up=normalized(a.up*(1-t)+b.up*t);p.left=normalized(a.left*(1-t)+b.left*t);
    p.level=mix(a.level,b.level,t);p.discharge=mix(a.discharge,b.discharge,t);p.width=riverWidth(p.discharge);
    p.depth=mix(a.width*a.depth,b.width*b.depth,t)/p.width;p.along=mix(a.along,b.along,t);
    const double ds=b.along-a.along;
    const auto cubic=[&](double v0,double v1,double rate0,double rate1,double& value,double& rate) {
        const double m0=rate0*ds,m1=rate1*ds,k=3*(v1-v0)-2*m0-m1,l=2*(v0-v1)+m0+m1;
        value=v0+t*(m0+t*(k+t*l));rate=(m0+t*(2*k+3*t*l))/ds;
    };
    cubic(a.phase,b.phase,a.phaseRate,b.phaseRate,p.phase,p.phaseRate);
    cubic(a.amplitude,b.amplitude,a.amplitudeRate,b.amplitudeRate,p.amplitude,p.amplitudeRate);
    p.leftRock=mix(a.leftRock,b.leftRock,t);p.rightRock=mix(a.rightRock,b.rightRock,t);
    return p;
}
double hardness(Rock rock) {
    switch(rock) {
        case Rock::Shale:return .10;
        case Rock::Sandstone:return .32;
        case Rock::Limestone:return .64;
        case Rock::Basalt:return .82;
        case Rock::Granite:case Rock::Gneiss:return .94;
        default:return .88;
    }
}
double bankRock(const World& base,Vec3 up,double stage) {
    const double surface=base.naturalElevation(up);
    return hardness(base.geology(up,surface,false).rockAt(std::min(surface,stage+4)).rock);
}
RiverPoint bendPoint(RiverPoint p,const RiverReach& reach,double radius) {
    const double u=p.phase,v=.43*u+reach.offsetPhase,a=u+.66*std::sin(v),b=.57*u+1.8*reach.offsetPhase;
    const double sa=std::sin(a),sb=std::sin(b),wave=.77*sa+.39*sb;
    const double change=.77*std::cos(a)*(1+.66*.43*std::cos(v))+.39*.57*std::cos(b);
    const double length=reach.points.back().along;
    const double fade=std::min(1400.,length*.35);
    const double t=clamp(std::min(p.along,length-p.along)/fade,0.,1.);
    const double gate=t*t*(3-2*t),gateRate=6*t*(1-t)/fade*(p.along<length*.5 ? 1 : -1);
    const double offset=p.amplitude*gate*wave;
    const double derivative=p.amplitude*gate*change*p.phaseRate+(p.amplitudeRate*gate+p.amplitude*gateRate)*wave;
    const auto down=cross(p.left,p.up);
    p.up=normalized(p.up+p.left*(offset/radius));
    p.left=normalized(cross(p.up,down+p.left*derivative));
    p.bend=gate*clamp(-.83*sa-.17*sb,-1.,1.);
    return p;
}
void shapeIsland(RiverPoint& p,const RiverReach& reach) {
    p.barStrength=p.barRadius=p.barStation=0;
    if(p.width<100 || p.along<800 || p.along>std::min(reach.mouth,reach.points.back().along)-800) return;
    const double period=reach.islandSpacing;
    const auto cell=static_cast<std::uint64_t>(p.along/period);
    const auto key=hash64(reach.seed^hash64(cell+173));
    const double rock=.5*(p.leftRock+p.rightRock);
    if(randomUnit(key)>.60-.25*rock) return;
    const double mid=(static_cast<double>(cell)+.34+.32*randomUnit(key+1))*period;
    const double halfLength=std::min(.28*period,p.width*(1.55+1.8*randomUnit(key+2)));
    const double u=(p.along-mid)/halfLength;
    if(std::abs(u)>=1) return;
    const double envelope=1-smoothstep(0.,1.,std::abs(u));
    const double clearance=std::min(p.along,std::min(reach.mouth,reach.points.back().along)-p.along);
    p.barStrength=(1.65+.70*randomUnit(key+3))*envelope*smoothstep(100,155,p.width)*smoothstep(800,1500,clearance);
    p.barRadius=(.14+.09*randomUnit(key+4))*(.8+.2*envelope);
    p.barStation=(randomUnit(key+5)-.5)*.32+.075*u;
}
}
RiverSection riverSection(double q,double slope,double n) {
    if(!std::isfinite(q) || q<0 || !std::isfinite(slope) || slope<0 || !std::isfinite(n) || n<=0)
        throw std::invalid_argument("Invalid river hydraulics");
    if(q==0) return {};
    const double width=riverWidth(q);
    const double frictionSlope=clamp(slope,minimumSlope,.04);
    const auto conveyance=[&](double d) {const double area=.8*width*d,perimeter=.6*width+2*std::hypot(.2*width,d);return area*std::pow(area/perimeter,2./3)*std::sqrt(frictionSlope)/n;};
    double low=0,high=1;while(conveyance(high)<q) high*=2;
    for(int i=0;i<36;++i) {const double mid=(low+high)/2;if(conveyance(mid)<q) low=mid;else high=mid;}
    const double depth=std::max((low+high)/2,q/(.8*width*6));
    return {width,depth,q/(.8*width*depth)};
}
std::optional<RiverKind> riverKind(std::string_view name) {
    if(name=="small") return RiverKind::Small;
    if(name=="great") return RiverKind::Great;
    if(name=="island") return RiverKind::Island;
    if(name=="stream") return RiverKind::Stream;
    if(name=="river") return RiverKind::River;
    if(name=="major") return RiverKind::Major;
    return {};
}
RiverNetwork::RiverNetwork(const World& world) : base_(world) {
    static std::atomic<std::uint64_t> nextIdentity{1};
    cacheIdentity_=nextIdentity.fetch_add(1,std::memory_order_relaxed);
    base_.waterNetwork_.reset();base_.landscape_.reset();base_.modules().set(Module::Rivers,false);base_.modules().set(Module::InlandWaters,false);
    const auto& config=base_.config();const double radius=config.radius,sea=config.seaLevel;
    nodes_.resize(columns*rows);std::vector<bool> visited(nodes_.size());std::vector<int> order;
    using Queue=std::pair<double,int>;std::priority_queue<Queue,std::vector<Queue>,std::greater<>> queue;
    const auto index=[](int x,int y){return y*columns+wrap(x,columns);};
    double lowest=1e30;int lowestId=0;
    for(int y=0;y<rows;++y) for(int x=0;x<columns;++x) {
        const int id=index(x,y);auto& node=nodes_[static_cast<std::size_t>(id)];
        node.up=direction(-pi/2+pi*(y+.5)/rows,-pi+tau*(x+.5)/columns);
        node.elevation=base_.naturalElevation(node.up);node.ocean=node.elevation<=sea;
        node.area=radius*radius*tau/columns*(std::sin(-pi/2+pi*(y+1)/rows)-std::sin(-pi/2+pi*y/rows));
        node.runoff=node.ocean ? 0 : base_.annualRainfall(node.up)*.001*.32*node.area/config.year;
        node.discharge=node.runoff;totalRunoff_+=node.runoff;
        if(node.elevation<lowest) {lowest=node.elevation;lowestId=id;}
        if(node.ocean) {node.filled=sea;node.level=sea;visited[static_cast<std::size_t>(id)]=true;queue.emplace(sea,id);}
    }
    const double outlet=queue.empty() ? lowest : sea;
    if(queue.empty()) {visited[static_cast<std::size_t>(lowestId)]=true;nodes_[static_cast<std::size_t>(lowestId)].filled=lowest;nodes_[static_cast<std::size_t>(lowestId)].level=lowest;queue.emplace(lowest,lowestId);}
    // Priority flood assigns every cell an earlier downstream receiver, including
    // depressions. Distances define a strictly descending conditioned profile.
    while(!queue.empty()) {
        const auto [height,id]=queue.top();queue.pop();order.push_back(id);const int x=id%columns,y=id/columns;
        for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
            if((!dx && !dy) || y+dy<0 || y+dy>=rows) continue;
            const int next=index(x+dx,y+dy);if(visited[static_cast<std::size_t>(next)]) continue;
            auto& n=nodes_[static_cast<std::size_t>(next)];const auto& parent=nodes_[static_cast<std::size_t>(id)];
            const double span=distance(n.up,parent.up,radius);
            n.downstream=id;n.distance=parent.distance+span;n.filled=std::max(n.elevation,height+minimumSlope*span);
            n.level=std::max(outlet+minimumSlope*n.distance,n.elevation-2);
            visited[static_cast<std::size_t>(next)]=true;queue.emplace(n.filled,next);
        }
    }
    for(auto it=order.rbegin();it!=order.rend();++it) {
        const auto& n=nodes_[static_cast<std::size_t>(*it)];
        if(n.downstream>=0) {auto& parent=nodes_[static_cast<std::size_t>(n.downstream)];parent.discharge+=n.discharge;parent.area+=n.area;}
        else oceanDischarge_+=n.discharge;
    }
    // Resolve headwaters first. Every reach contributes its upper bound to the
    // downstream junction; a later pass shares the final junction level exactly.
    for(auto it=order.rbegin();it!=order.rend();++it) {
        auto& n=nodes_[static_cast<std::size_t>(*it)];if(n.downstream<0 || n.ocean || n.discharge<.02) continue;
        auto& parent=nodes_[static_cast<std::size_t>(n.downstream)];
        const double lengthMetres=distance(n.up,parent.up,radius);const Vec3 middle=normalized(n.up+parent.up);
        const Vec3 left=normalized(cross(middle,parent.up-n.up));
        // A bounded valley search bends edges away from high ridges while keeping
        // the global drainage graph intact. These are initial geological shapes.
        double bend=0,best=1e30;
        for(double fraction:{-.12,-.06,0.,.06,.12}) {
            double cost=0;
            for(int k=1;k<8;++k) {const double t=k/8.;const auto p=normalized(n.up*(1-t)+parent.up*t+left*(fraction*lengthMetres*std::sin(pi*t)/radius));cost+=base_.naturalElevation(p);}
            cost+=std::abs(fraction)*1500;if(cost<best) {best=cost;bend=fraction;}
        }
        const int count=std::max(2,static_cast<int>(std::ceil(lengthMetres/3000)));
        RiverReach reach;reach.node=static_cast<std::size_t>(*it);
        reach.seed=hash64(config.seed^hash64(reach.node));reach.offsetPhase=tau*randomUnit(reach.seed);
        reach.islandSpacing=3700+3300*randomUnit(reach.seed+1);
        reach.points.reserve(static_cast<std::size_t>(count+1));
        double height=n.level,along=0;
        for(int k=0;k<=count;++k) {
            const double t=static_cast<double>(k)/count;
            const auto p=normalized(n.up*(1-t)+parent.up*t+left*(bend*lengthMetres*std::sin(pi*t)/radius));
            const double step=k ? distance(p,reach.points.back().up,radius) : 0;along+=step;
            const double floor=outlet+minimumSlope*mix(n.distance,parent.distance,t);
            if(k) height=std::max(floor,std::min(height-minimumSlope*step,base_.naturalElevation(p)-2));
            const double q=std::max(.02,n.discharge-n.runoff+n.runoff*t);
            reach.points.push_back({p,left,height,q,0,0,along});
        }
        parent.level=std::min(parent.level,reach.points.back().level);reaches_.push_back(std::move(reach));
    }
    for(std::size_t ri=0;ri<reaches_.size();++ri) {
        auto& reach=reaches_[ri];auto& points=reach.points;const auto& node=nodes_[reach.node];
        points.front().level=node.level;points.back().level=nodes_[static_cast<std::size_t>(node.downstream)].level;
        for(std::size_t j=0;j<points.size();++j) {
            const auto before=j ? j-1 : j,after=std::min(j+1,points.size()-1);
            const double span=distance(points[before].up,points[after].up,radius);
            const double slope=std::max(minimumSlope,(points[before].level-points[after].level)/std::max(1.,span));
            const auto section=riverSection(points[j].discharge,slope);
            points[j].width=section.width;points[j].depth=section.depth;
            maximumWidth_=std::max(maximumWidth_,section.width);
            points[j].left=normalized(cross(points[j].up,points[after].up-points[before].up));
        }
        // Measure the strata at the two banks on a regional grid. Interpolate through
        // changes of bedrock rather than introducing a step at the next drainage knot.
        for(std::size_t first=0;first+1<points.size();) {
            const auto last=std::min(first+4,points.size()-1);
            const auto sampleBanks=[&](RiverPoint& p) {
                const double offset=std::max(12.,.56*p.width)/radius;
                p.leftRock=bankRock(base_,normalized(p.up+p.left*offset),p.level);
                p.rightRock=bankRock(base_,normalized(p.up-p.left*offset),p.level);
            };
            if(first==0) sampleBanks(points[first]);
            sampleBanks(points[last]);
            for(auto j=first+1;j<last;++j) {
                const double t=(points[j].along-points[first].along)/(points[last].along-points[first].along);
                points[j].leftRock=mix(points[first].leftRock,points[last].leftRock,t);
                points[j].rightRock=mix(points[first].rightRock,points[last].rightRock,t);
            }
            first=last;
        }
        double lastRate=0;
        for(std::size_t j=0;j<points.size();++j) {
            auto& p=points[j];const double rock=.5*(p.leftRock+p.rightRock);
            p.amplitude=std::min(1150.,(5+1.22*p.width)*(1-.48*rock));
            const double rate=tau/(75+9.4*p.width);
            p.phase=j ? points[j-1].phase+std::min(lastRate,rate)*(p.along-points[j-1].along) : tau*randomUnit(reach.seed+2);
            lastRate=rate;
        }
        for(std::size_t j=0;j<points.size();++j) {
            const auto& a=points[j==0 ? 0 : j-1];const auto& b=points[std::min(j+1,points.size()-1)];
            points[j].phaseRate=(b.phase-a.phase)/(b.along-a.along);
            points[j].amplitudeRate=(b.amplitude-a.amplitude)/(b.along-a.along);
        }
        indexSurface(ri);
    }
    buildCirculation();
}
double RiverNetwork::surfaceMargin(Vec3 up,double h) const {
    // Both clearances are in metres. Classify the undisturbed land, before
    // carving a valley could turn an ice field or seabed into a warm river.
    return std::min(h-base_.config().seaLevel,(base_.referenceTemperature(up,h)-permanentIceTemperature)/.0065);
}
void RiverNetwork::indexSurface(std::size_t ri) {
    auto& reach=reaches_[ri];const auto& knots=reach.points;const auto& config=base_.config();

    struct Probe {RiverPoint p;double coast,margin;};
    const auto probe=[&](RiverPoint p) {
        const auto up=bendPoint(p,reach,config.radius).up;const double h=base_.naturalElevation(up);
        return Probe{p,h-config.seaLevel,surfaceMargin(up,h)};
    };
    std::vector<RiverPoint> points;points.reserve(knots.size());points.push_back(knots.front());
    auto previous=probe(knots.front());std::size_t start=0;
    for(std::size_t j=1;j<knots.size();++j) {
        if(std::isfinite(reach.mouth)) {points.push_back(knots[j]);continue;}
        const auto next=probe(knots[j]);
        const bool close=std::min(std::abs(previous.margin),std::abs(next.margin))<240 || previous.margin*next.margin<=0;
        const int steps=close ? std::max(1,static_cast<int>(std::ceil((next.p.along-previous.p.along)/180))) : 1;
        for(int i=1;i<=steps;++i) {
            const auto current=i==steps ? next : probe(interpolate(knots[j-1],knots[j],static_cast<double>(i)/steps));
            if((previous.margin>0)!=(current.margin>0)) {
                auto lo=previous,hi=current;
                while(hi.p.along-lo.p.along>.1) {
                    const auto mid=probe(interpolate(lo.p,hi.p,.5));
                    if((mid.margin>0)==(lo.margin>0)) lo=mid;else hi=mid;
                }
                const auto& edge=lo.margin>0 ? lo : hi;
                if(edge.p.along>points.back().along) points.push_back(edge.p);
                const auto boundary=points.size()-1;
                if(previous.margin>0) {if(start<boundary) reach.surface.emplace_back(start,boundary);}
                else start=boundary;
                if(current.coast<=0) reach.mouth=edge.p.along;
            }
            if(current.coast<=0) {reach.mouth=std::min(reach.mouth,current.p.along);break;}
            previous=current;
        }
        if(knots[j].along>points.back().along) points.push_back(knots[j]);
    }
    if(!std::isfinite(reach.mouth) && previous.margin>0 && start+1<points.size()) reach.surface.emplace_back(start,points.size()-1);
    reach.points=std::move(points);
    for(const auto& [first,last]:reach.surface) for(auto j=first;j<last;++j) {
        const auto key=bin(normalized(reach.points[j].up+reach.points[j+1].up));
        buckets_[key[1]*binsX+key[0]].push_back(segments_.size());segments_.push_back({ri,j});
    }
}
std::array<int,2> RiverNetwork::bin(Vec3 p) const {
    return {wrap(static_cast<int>(std::floor((longitude(p)+pi)*binsX/tau)),binsX),clamp(static_cast<int>(std::floor((latitude(p)+pi/2)*binsY/pi)),0,binsY-1)};
}
std::vector<std::size_t> RiverNetwork::candidates(Vec3 up,double radius) const {
    const auto b=bin(up);std::vector<std::size_t> found;
    const int dy=std::max(1,static_cast<int>(std::ceil(radius/(base_.config().radius*pi/binsY))));
    const int dx=std::min(binsX/2,1+static_cast<int>(std::ceil(radius/(base_.config().radius*tau/binsX*std::max(.02,std::cos(latitude(up)))))));
    for(int y=std::max(0,b[1]-dy);y<=std::min(binsY-1,b[1]+dy);++y) for(int x=b[0]-dx;x<=b[0]+dx;++x) {
        const auto it=buckets_.find(y*binsX+wrap(x,binsX));if(it!=buckets_.end()) found.insert(found.end(),it->second.begin(),it->second.end());
    }
    return found;
}
RiverPoint RiverNetwork::point(std::size_t reach,std::size_t segment,double t) const {
    const auto& route=reaches_.at(reach);const auto& points=route.points;
    auto p=interpolate(points.at(segment),points.at(segment+1),t);
    p=bendPoint(p,route,base_.config().radius);
    p.level=std::min(p.level,base_.config().seaLevel+.01*std::max(0.,route.mouth-p.along));
    shapeIsland(p,route);return p;
}
RiverSample RiverNetwork::sample(Vec3 up,double natural) const {
    // Atlases are immutable and shared by the simulation and mesh worker.
    // Only the single-query acceleration cache belongs to the calling thread.
    struct Cache {std::uint64_t identity=0;Vec3 up{};double natural=0;RiverSample sample;};
    static thread_local Cache cache;
    up=normalized(up);
    if(cache.identity==cacheIdentity_ && up.x==cache.up.x && up.y==cache.up.y && up.z==cache.up.z &&
       (!std::isfinite(natural) || natural==cache.natural)) return cache.sample;
    RiverSample best;double score=1e30;const double radius=base_.config().radius;
    bool checkedSurface=false;
    for(const auto id:candidates(up,std::max(10500.,3200+1.5*maximumWidth_))) {
        const auto s=segments_[id];const auto& pts=reaches_[s.reach].points;const auto& a=pts[s.point];const auto& b=pts[s.point+1];
        const auto delta=b.up-a.up;double t=clamp(dot(up-a.up,delta)/dot(delta,delta),0.0,1.0);
        const double approximateDistance=distance(up,normalized(a.up*(1-t)+b.up*t),radius);
        const double bendBound=1.20*std::max(a.amplitude,b.amplitude)+12;
        const double width=std::max(a.width,b.width),valleyLimit=std::max(6000.,1.5*width);
        if(approximateDistance>valleyLimit+bendBound) continue;
        if(!checkedSurface) {
            if(!std::isfinite(natural)) natural=base_.naturalElevation(up);
            if(surfaceMargin(up,natural)<=0) break;
            checkedSurface=true;
        }
        const double valleyBound=std::min(valleyLimit,std::max(45.,width*2+std::max(std::abs(natural-a.level),std::abs(natural-b.level))*4));
        if(approximateDistance>valleyBound+bendBound) continue;
        // A broad valley follows the drainage axis. Resolve individual bends only
        // inside its floodplain, where they can actually cut the bed or the banks.
        const double floodplain=bendBound+.75*width+10;
        const double bendWeight=1-smoothstep(floodplain,floodplain+std::max(40.,1.6*width),approximateDistance);
        const auto axis=normalized(delta);
        const double ds=b.along-a.along;
        RiverPoint p=interpolate(a,b,t);
        if(bendWeight>0) {
            const auto bent=[&](RiverPoint q) {
                q.amplitude*=bendWeight;q.amplitudeRate*=bendWeight;
                q=bendPoint(q,reaches_[s.reach],radius);q.bend*=bendWeight;return q;
            };
            p=bent(p);
            for(int k=0;k<8;++k) {
                const auto flow=cross(p.left,p.up);
                const double advance=dot(up-p.up,flow)*radius*dot(flow,axis);
                double next=clamp(t+advance/ds,0.,1.);
                const double error=dot(up-p.up,up-p.up);
                bool improved=false;
                while(std::abs(next-t)*ds>.002) {
                    const auto trial=bent(interpolate(a,b,next));
                    if(dot(up-trial.up,up-trial.up)<error) {t=next;p=trial;improved=true;break;}
                    next=.5*(next+t);
                }
                if(!improved) break;
            }
        }
        const auto& reach=reaches_[s.reach];
        p.level=std::min(p.level,base_.config().seaLevel+.01*std::max(0.,reach.mouth-p.along));
        const double away=distance(up,p.up,radius);
        if(away>valleyLimit || p.level<=base_.config().seaLevel+.02) continue;
        const double valley=std::min(valleyLimit,std::max(45.,p.width*2+std::abs(natural-p.level)*4));
        if(away>valley) continue;
        const auto flow=cross(p.left,p.up);
        const double stationError=dot(up-p.up,flow)*radius;
        if((t==0 && s.point>0 && stationError<-.02) ||
           (t==1 && s.point+2<pts.size() && stationError>.02)) continue;
        shapeIsland(p,reach);
        const auto section=riverProfile(p);
        const double lateral=std::copysign(away,dot(up-p.up,p.left)),x=lateral/p.width;
        const bool inside=away<=.5*p.width;
        const double grade=x<0 ? section.rightGrade : section.leftGrade;
        const double dry=std::max(0.,away-.5*p.width);
        const double lip=std::min(38.,1.4+.12*p.width);
        const double bankHeight=p.level+lip*(-std::expm1(-grade*dry/lip));
        const double bed=inside ? p.level+section.bedOffset(x) : mix(bankHeight,natural,smoothstep(.5*p.width,valley,away));
        const double rank=inside ? -100000.+away/p.width : bed-natural;
        if(rank>=score) continue;
        score=rank;
        best={true,inside && bed<p.level,p.up,normalized(flow-up*dot(flow,up)),away,lateral,p.level,bed,
            std::max(0.,p.level-bed),p.width,p.discharge,p.discharge/(.8*p.width*p.depth),p.along,std::max(minimumSlope,(a.level-b.level)/ds),
            inside && section.dryHalf>0 && std::abs(x-section.barCenter)<=section.dryHalf,grade};
        if(best.wet) {
            best.current=best.downstream*best.speed;
            if(p.barStrength>0) {
                // Transport an arm's streamlines with its island edge. The bank
                // stays fixed; the longitudinal component still carries Q / A.
                const double side=x<section.armEdge(0) ? -1. : 1.;
                const double weight=clamp((x-side*.5)/(section.armEdge(side)-side*.5),0.,1.);
                auto before=p,after=p;before.along-=1;after.along+=1;
                shapeIsland(before,reach);shapeIsland(after,reach);
                const double turn=.5*(riverProfile(after).armEdge(side)-riverProfile(before).armEdge(side))*p.width;
                best.current+=normalized(cross(up,best.downstream))*(turn*weight*dot(flow,axis)*best.speed);
            }
        }
    }
    cache={cacheIdentity_,up,natural,best};return best;
}
std::vector<std::pair<std::size_t,std::size_t>> RiverNetwork::nearby(Vec3 up,double radius) const {
    std::vector<std::pair<std::size_t,std::size_t>> result;
    const double limit=radius+std::max(4000.,3200+.5*maximumWidth_);
    for(const auto id:candidates(up,limit)) {const auto s=segments_[id];const auto& p=reaches_[s.reach].points;
        if(distance(up,normalized(p[s.point].up+p[s.point+1].up),base_.config().radius)<limit) result.emplace_back(s.reach,s.point);}
    return result;
}
RiverSite RiverNetwork::find(RiverKind kind,Vec3 near) const {
    double target=100;
    switch(kind) {
        case RiverKind::Stream:target=1.8;break;
        case RiverKind::Small:target=7;break;
        case RiverKind::River:target=16;break;
        case RiverKind::Major:break;
        case RiverKind::Great:target=riverWidth(6500);break;
        case RiverKind::Island:target=355;break;
    }
    double low=0,high=100000;
    for(int i=0;i<48;++i) {const double q=.5*(low+high);if(riverWidth(q)<target) low=q;else high=q;}
    const double desiredQ=.5*(low+high);
    double best=1e30;RiverSite site;bool found=false;
    for(std::size_t r=0;r<reaches_.size();++r) {
        const auto& reach=reaches_[r];const auto& pts=reach.points;
        for(const auto& [first,last]:reach.surface) for(auto j=first;j<last;j+=std::max<std::size_t>(1,(last-first)/12)) {
            const double dq=pts[j+1].discharge-pts[j].discharge;
            const double t=dq>0 && desiredQ>=pts[j].discharge && desiredQ<=pts[j+1].discharge ? (desiredQ-pts[j].discharge)/dq : .5;
            const auto p=point(r,j,t);
            if(p.level<base_.config().seaLevel+5 || (kind==RiverKind::Great && p.discharge<3000)) continue;
            const auto profile=riverProfile(p);
            if(kind==RiverKind::Island ? profile.dryHalf*p.width<8 : profile.dryHalf>0) continue;
            const double slope=(pts[j].level-pts[j+1].level)/std::max(1.,pts[j+1].along-pts[j].along);
            if(slope>.025) continue;
            double score=std::abs(std::log(p.width/target))*8+length(p.up-near);
            if(score>=best) continue;
            const double h=base_.naturalElevation(p.up);
            score+=.0003*std::abs(h-p.level)+2.4*(1-smoothstep(280.,650.,base_.annualRainfall(p.up)))+
                2.4*(1-smoothstep(273.15,282.15,base_.referenceTemperature(p.up,h)));
            if(score>=best) continue;
            const auto crossPoint=[&](double x){return normalized(p.up+p.left*(x*p.width/base_.config().radius));};
            const double preferredBank=kind==RiverKind::Island && profile.rightGrade>profile.leftGrade ? -1. : 1.;
            const double setback=kind==RiverKind::Island ? clamp(.13*p.width,15.,60.) : 5.;
            for(double sign:{preferredBank,-preferredBank}) {
                const auto center=kind==RiverKind::Island ? crossPoint(.5*(profile.barCenter+sign*(profile.dryHalf+.5))) : p.up;
                const auto water=sample(center);
                if(!water.wet || std::abs(water.width-p.width)>.1*p.width) continue;
                const auto bank=crossPoint(sign*(.5+setback/p.width));
                const double bankHeight=base_.naturalElevation(bank);
                if(surfaceMargin(bank,bankHeight)<=0 || sample(bank,bankHeight).wet) continue;
                const auto island=kind==RiverKind::Island ? crossPoint(profile.barCenter) : Vec3{};
                if(kind==RiverKind::Island && !sample(island).island) continue;
                site={bank,center,water.downstream,p.width,water.discharge,island};best=score;found=true;break;
            }
        }
    }
    if(!found) throw std::runtime_error("No matching exposed river site on this planet");
    return site;
}
std::vector<RiverMapLine> RiverNetwork::mapLines(bool majorOnly) const {
    std::vector<RiverMapLine> lines;
    for(std::size_t r=0;r<reaches_.size();++r) {
        const auto& reach=reaches_[r];
        for(const auto& [first,last]:reach.surface) {
            const auto& pts=reach.points;
            if(majorOnly && pts[last].discharge<globeRiverDischarge) continue;
            auto start=first;double t=0;
            if(majorOnly) {
                while(start+1<last && pts[start+1].discharge<globeRiverDischarge) ++start;
                if(pts[start].discharge<globeRiverDischarge)
                    t=(globeRiverDischarge-pts[start].discharge)/(pts[start+1].discharge-pts[start].discharge);
            }
            auto& mapped=lines.emplace_back();mapped.discharge=pts[last].discharge;
            auto& line=mapped.points;line.push_back(point(r,start,t).up);
            for(auto j=start+1;j<last;j+=2) line.push_back(point(r,j,0).up);
            line.push_back(point(r,last-1,1).up);
        }
    }
    return lines;
}
void RiverNetwork::buildCirculation() {
    const std::size_t size=nodes_.size();streamfunction_.assign(size,0);std::vector<bool> active(size);
    std::vector<std::array<double,5>> coefficients(size);std::vector<std::array<int,4>> neighbours(size);
    std::vector<double> rhs(size),residual(size),search(size),product(size);
    const double radius=base_.config().radius,dlat=pi/rows,dlon=tau/columns;
    const auto stress=[](double lat){const double wind=-7*std::cos(3*lat)*std::cos(lat)-3*std::exp(-std::pow((std::abs(lat)-radians(80))/radians(10),2));return 1.225*.0014*wind*std::abs(wind);};
    for(int y=1;y<rows-1;++y) for(int x=0;x<columns;++x) {
        const auto i=static_cast<std::size_t>(y*columns+x);neighbours[i]={y*columns+wrap(x-1,columns),y*columns+wrap(x+1,columns),(y-1)*columns+x,(y+1)*columns+x};
        active[i]=nodes_[i].ocean;for(int j:neighbours[i]) active[i]=active[i] && nodes_[static_cast<std::size_t>(j)].ocean;
        if(!active[i]) continue;
        const double lat=-pi/2+(y+.5)*dlat,c=std::cos(lat);
        const double ew=dlat/(c*dlon),south=std::cos(lat-dlat/2)*dlon/dlat,north=std::cos(lat+dlat/2)*dlon/dlat;
        coefficients[i]={2*ew+south+north,ew,ew,south,north};
        const double curl=-(stress(lat+dlat/2)*std::cos(lat+dlat/2)-stress(lat-dlat/2)*std::cos(lat-dlat/2))/(radius*c*dlat);
        rhs[i]=curl*radius*radius*c*dlat*dlon/(1025*50*(1./86400));
    }
    residual=rhs;search=rhs;
    const auto dotVector=[](const auto& a,const auto& b){return std::inner_product(a.begin(),a.end(),b.begin(),0.);};
    const double original=dotVector(rhs,rhs);double rr=original;
    for(int iteration=0;iteration<800 && rr>std::max(1e-24,original*1e-16);++iteration) {
        for(std::size_t i=0;i<size;++i) {product[i]=0;if(!active[i]) continue;const auto& c=coefficients[i];product[i]=c[0]*search[i];for(unsigned j=0;j<4;++j) product[i]-=c[j+1]*search[static_cast<std::size_t>(neighbours[i][j])];}
        const double denominator=dotVector(search,product);if(denominator<=0) break;const double alpha=rr/denominator;
        for(std::size_t i=0;i<size;++i) {streamfunction_[i]+=alpha*search[i];residual[i]-=alpha*product[i];}
        const double next=dotVector(residual,residual),beta=next/rr;for(std::size_t i=0;i<size;++i) search[i]=residual[i]+beta*search[i];rr=next;
    }
    circulationResidual_=original>0 ? std::sqrt(rr/original) : 0;
}
Vec3 RiverNetwork::oceanCurrent(Vec3 up,double below) const {
    up=normalized(up);const double depth=base_.config().seaLevel-base_.naturalElevation(up);if(depth<=0) return {};
    const double lat=latitude(up),gx=(longitude(up)+pi)*columns/tau-.5,gy=(lat+pi/2)*rows/pi-.5;
    const int x=static_cast<int>(std::floor(gx)),y=clamp(static_cast<int>(std::floor(gy)),0,rows-2);const double tx=gx-std::floor(gx),ty=clamp(gy-y,0.,1.);
    const auto at=[&](int dx,int dy){return streamfunction_[static_cast<std::size_t>((y+dy)*columns+wrap(x+dx,columns))];};
    const double eastVelocity=mix(at(0,1)-at(0,0),at(1,1)-at(1,0),tx)/(base_.config().radius*pi/rows);
    const double northVelocity=-mix(at(1,0)-at(0,0),at(1,1)-at(0,1),ty)/(base_.config().radius*std::max(.02,std::cos(lat))*tau/columns);
    return (east(up)*eastVelocity+north(up)*northVelocity)*(smoothstep(0,30,depth)*std::exp(-std::max(0.,below)/80));
}
} // namespace planet
