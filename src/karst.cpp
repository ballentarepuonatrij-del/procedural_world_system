#include "planet/karst.hpp"


namespace planet {
namespace {
void addSection(Karst& k,CaveNode a,CaveNode b) {
    const double dx=b.x-a.x,dz=b.z-a.z,padding=1.18*std::max(a.width,b.width)+4;
    const auto index=static_cast<unsigned short>(k.passages.size());
    const auto& p=k.passages.emplace_back(CavePassage{a,b,dx,dz,1/(dx*dx+dz*dz),
        std::min(a.x,b.x)-padding,std::max(a.x,b.x)+padding,std::min(a.z,b.z)-padding,std::max(a.z,b.z)+padding});
    const auto binX=[](double x) {return clamp(static_cast<int>(std::floor(x/Karst::bin))-Karst::binX,0,Karst::binColumns-1);};
    const auto binZ=[](double z) {return clamp(static_cast<int>(std::floor(z/Karst::bin))-Karst::binZ,0,Karst::binRows-1);};
    for(int iz=binZ(p.minZ);iz<=binZ(p.maxZ);++iz) for(int ix=binX(p.minX);ix<=binX(p.maxX);++ix)
        k.passageBins[static_cast<std::size_t>(iz*Karst::binColumns+ix)].push_back(index);
}
void connect(Karst& k,CaveNode a,CaveNode b,std::uint64_t site,double bend=1) {
    const auto id=hash64(site+1891*k.routes.size());
    const double dx=b.x-a.x,dz=b.z-a.z,span=std::hypot(dx,dz);
    const double turn=(randomUnit(id)<.5 ? -1 : 1)*mix(.13,.33,randomUnit(id+1));
    const double reverse=(randomUnit(id+2)<.5 ? -1 : 1)*mix(.13,.26,randomUnit(id+3));
    const double phase=tau*randomUnit(id+4),roof=tau*randomUnit(id+5);
    const auto first=k.passages.size();
    const auto count=static_cast<unsigned>(std::ceil(span/5.5));
    auto previous=a;
    for(unsigned i=1;i<=count;++i) {
        const double t=static_cast<double>(i)/count,arch=std::sin(pi*t);
        // An asymmetric bend followed by a counterbend. Offsets vanish at both
        // junctions. Short bedding passages meander less than long fracture runs.
        const double offset=bend*(turn*arch+reverse*std::sin(tau*t)+.035*arch*std::sin(2*tau*t+phase));
        const double undercut=arch*std::sin(tau*t+phase);
        CaveNode node{mix(a.x,b.x,t)-dz*offset,mix(a.z,b.z,t)+dx*offset,
            mix(a.y,b.y,t)+1.2*arch*std::sin(tau*t+roof),
            mix(a.width,b.width,t)*(1+.23*undercut),mix(a.height,b.height,t)*(1+.26*arch*std::sin(tau*t+roof))};
        if(i==count) node=b;
        addSection(k,previous,node);previous=node;
    }
    k.routes.push_back({a,b,first,count});
}
double routeDistance(const Karst& k,double x,double z) {
    double distance=1e6;
    for(const auto& p:k.passages) {
        const double t=clamp(((x-p.a.x)*p.dx+(z-p.a.z)*p.dz)*p.inverseLengthSquared,0.,1.);
        distance=std::min(distance,std::hypot(x-p.a.x-t*p.dx,z-p.a.z-t*p.dz));
    }
    return distance;
}
void layCalcite(Karst& k,const CaveSite& site) {
    for(int iz=0;iz<Karst::rows;++iz) for(int ix=0;ix<Karst::columns;++ix) {
        const auto i=static_cast<std::size_t>(iz*Karst::columns+ix);
        const auto id=hash64(site.id^hash64(i+0xd817));
        const double x=Karst::cell*(Karst::firstX+ix+.32+.36*randomUnit(id));
        const double z=Karst::cell*(Karst::firstZ+iz+.32+.36*randomUnit(id+1));
        // Drips collect along bedding joints. Adjacent wet cells form clusters.
        const double seep=.5+.5*std::sin(.15*x+.062*z+k.phase+1.6*std::sin(.073*z+k.crossPhase));
        if(randomUnit(id+2)>.28+.66*seep || std::hypot(x-k.shaft.x,z-k.shaft.z)<k.shaftRadius+7) continue;
        const auto c=k.column(x,z,site.base);
        if(c.field<.23 || c.ceiling>site.base+k.surface(x,z)-2) continue;
        const double h=c.ceiling-c.floor;
        if(h<4) continue;
        const double size=randomUnit(id+3),kind=randomUnit(id+4);
        const bool path=routeDistance(k,x,z)<3.2;
        double upper=kind>.16 ? std::min(h-(path ? 3.2 : 1.8),(.65+size*size*5.7)*(.65+.65*seep)) : 0.;
        double lower=!path && kind<.79 ? std::min(h-upper-.65,.48+4.4*size*randomUnit(id+5)) : 0.;
        if(!path && seep>.70 && size>.83 && h<18 && kind<.65) {
            // Long-lived drip points can bridge a low gallery.
            lower=h*mix(.36,.58,randomUnit(id+6));upper=h-lower+.18;
        }
        if(upper<=0 && lower<=0) continue;
        k.calcite.push_back({id,x,z,c.floor,c.ceiling,lower,upper,std::min(1.65,.29+.30*lower),
                             std::min(1.65,.23+.20*upper)});
        k.depositIndex[i]=static_cast<short>(k.calcite.size());
    }
}
}
void generateKarst(CaveSite& site) {
    const auto pick=[&](unsigned salt,double a,double b) {return mix(a,b,randomUnit(site.id+salt));};
    auto k=std::make_shared<Karst>();
    k->phase=pick(6,0,tau);k->crossPhase=pick(7,0,tau);
    // Bedding-plane trunk, descending fracture and two independently sized chambers.
    site.nodes={{{0,-65,3,13,6},{0,-25,3,15,7},{pick(11,4,15),25,2,11,6},
        {pick(12,-21,-8),70,0,15,8},{pick(13,0,13),125,-2,12,6},{pick(14,12,27),190,-3,15,8},
        {pick(15,-9,12),pick(16,235,255),-4,pick(17,21,32),pick(18,11,17)},
        {pick(19,-51,-37),108,-9,10,6},{pick(20,-78,-56),166,pick(21,-26,-18),12,8},
        {pick(22,-66,-44),pick(23,202,220),-24,pick(24,16,24),pick(25,9,15)}}};
    site.links={{{0,1},{1,2},{2,3},{3,4},{4,5},{5,6},{3,7},{7,8},{8,9}}};
    for(const auto& link:site.links) {
        const double bend=link[0]==0 ? .26 : (link[0]==1 ? .57 : 1.);
        connect(*k,site.nodes[link[0]],site.nodes[link[1]],site.id,bend);
    }
    k->doline={pick(26,-128,-112),pick(27,117,144),10,12,7};
    k->shaft={pick(28,55,72),pick(29,148,174),-13,15,10};
    k->shaftRadius=pick(30,6.8,9.3);
    const auto& deep=site.nodes[8];
    const CaveNode ramp{mix(deep.x,k->doline.x,.58)-4,mix(deep.z,k->doline.z,.58)-5,-4,10,6};
    connect(*k,deep,ramp,site.id,.85);connect(*k,ramp,k->doline,site.id,.55);
    connect(*k,site.nodes[4],k->shaft,site.id);
    if(pick(31,0,1)<.67) connect(*k,k->shaft,site.nodes[5],site.id);
    if(pick(32,0,1)<.58) connect(*k,site.nodes[9],site.nodes[6],site.id);
    layCalcite(*k,site);
    site.karst=std::move(k);
}
double Karst::surface(double x,double z) const {
    const double brow=z+5.5*std::sin(.087*x+phase)+2.4*std::sin(.17*x+crossPhase);
    const double backbone=68*smoothstep(-40,65,brow)*(1-smoothstep(310,410,z));
    const double shoulder=1-.26*smoothstep(30,135,std::abs(x));
    const double folds=6*std::sin(.041*x+.023*z+phase)+3*std::sin(.067*z-.022*x+crossPhase);
    double height=backbone*shoulder+folds*smoothstep(-35,35,z)*(1-smoothstep(310,410,z));
    const double sink=std::hypot((x-doline.x)*.83,z-doline.z);
    height=mix(8.,height,smoothstep(10,65,sink));
    const double pit=std::hypot(x-shaft.x,(z-shaft.z)*1.12);
    return mix(28.,height,smoothstep(12,46,pit));
}
double Karst::skylight(double x,double z) const {
    const double sink=std::hypot(x-doline.x,z-doline.z),pit=std::hypot(x-shaft.x,z-shaft.z);
    const double light=1-smoothstep(4,44,sink);
    return std::max(light,.64*(1-smoothstep(shaftRadius,shaftRadius+30,pit)));
}
CaveColumn Karst::column(double x,double z,double base) const {
    if(x < -150 || x>110 || z < -86 || z>295) return {base,base,-2};
    const double bedding=std::sin(z*.086+x*.031+phase);
    const double fold=std::sin(x*.104-z*.049+crossPhase);
    const double wx=x+1.75*bedding+.57*std::sin(.195*z+crossPhase);
    const double wz=z+1.4*fold;
    const double swell=1+.09*bedding+.055*fold;
    double bed=0,vault=0,centerSum=0,weightSum=0,field=-2,nearest=base;
    const int ix=static_cast<int>(std::floor(x/bin))-binX,iz=static_cast<int>(std::floor(z/bin))-binZ;
    const auto& nearby=passageBins[static_cast<std::size_t>(iz*binColumns+ix)];
    for(const auto index:nearby) {
        const auto& p=passages[index];
        if(x<p.minX || x>p.maxX || z<p.minZ || z>p.maxZ) continue;
        const double along=((wx-p.a.x)*p.dx+(wz-p.a.z)*p.dz)*p.inverseLengthSquared;
        const double t=clamp(along,0.,1.);
        const double dx=wx-p.a.x-t*p.dx,dz=wz-p.a.z-t*p.dz;
        const double width=mix(p.a.width,p.b.width,t)*swell;
        const double f=1-(dx*dx+dz*dz)/(width*width);
        const double center=mix(p.a.y,p.b.y,clamp(along,-.18,1.18))+.7*bedding+.43*fold;
        if(f>field) {field=f;nearest=base+center;}
        if(f<=0) continue;
        const double height=mix(p.a.height,p.b.height,t),section=std::sqrt(f);
        // Flat sediment benches, high joint-controlled recesses and scalloped vaults.
        // Blend the elevations of intersecting passages. A dying end cap must
        // lose its influence continuously where it meets a graded passage.
        const double weight=f*f;
        centerSum+=weight*center;weightSum+=weight;
        bed=std::max(bed,section*(height*(.73+.16*section)+.35*fold));
        vault=std::max(vault,section*(height*(1.04+.16*fold)+1.2*bedding+
                       .62*std::sin(.27*x+.13*z+phase)));
    }
    if(field<=0) return {nearest,nearest,field};
    const double center=base+centerSum/weightSum;
    const double dx=x-shaft.x,dz=z-shaft.z;
    if(std::abs(dx)<14 && std::abs(dz)<14) {
        const double px=dx+.48*bedding,pz=dz*1.12+.55*fold;
        const double azimuth=std::atan2(pz,px);
        const double rim=shaftRadius*(1+.095*std::sin(3*azimuth+phase)+.055*std::sin(5*azimuth+crossPhase));
        const double rise=1-smoothstep(.72,1.22,std::hypot(px,pz)/rim);
        vault+=89*(rise-.022*std::sin(3*tau*rise));
    }
    return {center-bed,center+vault,field};
}
void Karst::obstruct(CaveColumn& c,double x,double z) const {
    const int ix=static_cast<int>(std::floor(x/cell))-firstX,iz=static_cast<int>(std::floor(z/cell))-firstZ;
    if(ix<0 || ix>=columns || iz<0 || iz>=rows) return;
    const auto index=depositIndex[static_cast<std::size_t>(iz*columns+ix)];
    if(!index) return;
    const auto& d=calcite[static_cast<std::size_t>(index-1)];
    const double r=std::hypot(x-d.x,z-d.z);
    // Inverse of the rendered tapered profile, with a round collision envelope.
    if(d.lower>0 && r<d.lowerRadius) c.floor=std::max(c.floor,d.floor+d.lower*(1-r/d.lowerRadius));
    if(d.upper>0 && r<d.upperRadius) c.ceiling=std::min(c.ceiling,d.ceiling-d.upper*(1-r/d.upperRadius));
}
CaveRope shaftRope(const CaveSite& site) {
    const auto& k=*site.karst;const auto& shaft=k.shaft;
    const double r=k.shaftRadius,top=site.base+k.surface(shaft.x+1.28*r,shaft.z);
    const double x=shaft.x+.52*r,z=shaft.z;
    return {{{{shaft.x+1.28*r,top+.08,z},{shaft.x+.78*r,top+.08,z},
              {x,top-4,z},{x,site.columnLocal(x,z).floor+.10,z}}}};
}
double CaveRope::length() const {
    double sum=0;for(std::size_t i=1;i<points.size();++i) sum+=planet::length(points[i]-points[i-1]);
    return sum;
}
Vec3 CaveRope::at(double distance) const {
    for(std::size_t i=1;i<points.size();++i) {
        const auto d=points[i]-points[i-1];const double span=planet::length(d);
        if(distance<=span) return points[i-1]+d*clamp(distance/span,0.,1.);
        distance-=span;
    }
    return points.back();
}
double CaveRope::nearest(Vec3 point) const {
    double closest=1e20,along=0,offset=0;
    for(std::size_t i=1;i<points.size();++i) {
        const auto d=points[i]-points[i-1];const double span=planet::length(d);
        const double t=clamp(dot(point-points[i-1],d)/(span*span),0.,1.);
        const auto delta=point-(points[i-1]+d*t);const double squared=dot(delta,delta);
        if(squared<closest) {closest=squared;along=offset+span*t;}
        offset+=span;
    }
    return along;
}
} // namespace planet
