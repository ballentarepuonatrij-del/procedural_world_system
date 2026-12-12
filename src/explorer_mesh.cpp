#include "planet/explorer_body.hpp"

namespace planet {
namespace {
constexpr Color jacket{.13f,.285f,.185f},rib{.095f,.215f,.142f},pants{.17f,.295f,.49f},
    denim{.135f,.23f,.385f},leather{.37f,.216f,.115f},welt{.232f,.133f,.077f},
    tread{.15f,.098f,.067f},skin{.69f,.465f,.325f},knuckle{.684f,.427f,.306f},nail{.81f,.598f,.494f};
constexpr Vec3 vertical{0,1,0};
constexpr int sides=12;
using Ring=std::array<Vec3,sides>;
Ring oval(Vec3 center,double width,double depth,Vec3 axis=vertical) {
    static const auto profile=[] {
        std::array<std::array<double,2>,sides> p{};
        for(int j=0;j<sides;++j) {
            const auto rounded=[](double a){return std::copysign(std::pow(std::abs(a),.88),a);};
            p[j]={rounded(std::cos(tau*j/sides)),rounded(std::sin(tau*j/sides))};
        }
        return p;
    }();
    axis=normalized(axis);const auto back=normalized(cross(Vec3{1,0,0},axis)),right=cross(axis,back);
    Ring ring;
    for(int j=0;j<sides;++j) ring[j]=center+right*(width*profile[j][0])+back*(depth*profile[j][1]);
    return ring;
}
// Two closely spaced cuts on the front of the jacket form the placket.
auto jacketRing(Vec3 center,double width,double depth) {
    const auto profile=oval(center,width,depth);
    std::array<Vec3,sides+2> ring{};
    for(int j=0;j<9;++j) ring[j]=profile[j];
    ring[9]=profile[9]+(profile[8]-profile[9])*.095;
    ring[10]=profile[9]+Vec3{0,0,-.002};
    ring[11]=profile[9]+(profile[10]-profile[9])*.095;
    ring[12]=profile[10];ring[13]=profile[11];
    return ring;
}
template<std::size_t R,std::size_t N>
void loft(std::vector<BodyFace>& mesh,const std::array<std::array<Vec3,N>,R>& rings,
          const std::array<Color,R-1>& colors,bool head=false,int seam=-1) {
    std::array<std::array<Vec3,N>,R> normals;
    for(std::size_t r=0;r<R;++r) for(std::size_t j=0;j<N;++j) {
        const auto along=rings[std::min(r+1,R-1)][j]-rings[r ? r-1 : 0][j];
        normals[r][j]=normalized(cross(along,rings[r][(j+1)%N]-rings[r][(j+N-1)%N]));
    }
    for(std::size_t r=0;r+1<R;++r) for(std::size_t j=0;j<N;++j) {
        const auto k=(j+1)%N;
        const BodyVertex a{rings[r][j],normals[r][j]},b{rings[r+1][j],normals[r+1][j]},
                         c{rings[r+1][k],normals[r+1][k]},d{rings[r][k],normals[r][k]};
        const Color cloth=static_cast<int>(j)==seam ? rib : colors[r];
        mesh.push_back({{a,b,c},cloth,head});mesh.push_back({{a,c,d},cloth,head});
    }
    for(const auto r:{std::size_t{0},R-1}) {
        Vec3 center{};for(auto p:rings[r]) center+=p;center=center/static_cast<double>(N);
        for(std::size_t j=0;j<N;++j) {
            auto a=rings[r][j],b=rings[r][(j+1)%N];if(r) std::swap(a,b);
            const auto n=normalized(cross(a-center,b-center));
            mesh.push_back({{BodyVertex{center,n},BodyVertex{a,n},BodyVertex{b,n}},r ? colors.back() : colors.front(),head});
        }
    }
}
// Local sections are perpendicular to the bone. Their second axis follows
// the back of the hand so the nails follow the bend of the last phalanx.
template<std::size_t N>
std::array<Vec3,N> section(Vec3 center,Vec3 axis,Vec3 dorsal,double width,double depth) {
    static const auto circle=[] {
        std::array<Vec3,N> points;
        for(std::size_t j=0;j<N;++j) {
            const double angle=tau*static_cast<double>(j)/N;
            points[j]={std::cos(angle),std::sin(angle),0};
        }
        return points;
    }();
    const auto across=normalized(cross(axis,dorsal)),back=cross(across,axis);
    std::array<Vec3,N> ring;
    for(std::size_t j=0;j<N;++j) ring[j]=center+across*(width*circle[j].x)+back*(depth*circle[j].y);
    return ring;
}
void digit(std::vector<BodyFace>& mesh,Vec3 root,Vec3 base,Vec3 direction,Vec3 dorsal,
           double length,double radius,double curl,double grip=0) {
    const auto across=normalized(cross(direction,dorsal));
    const auto back=cross(across,direction);
    const auto bend=[&](double t,double closed) {
        const double a=mix(t*curl,closed,grip);
        return direction*std::cos(a)-back*std::sin(a);
    };
    const auto proximal=bend(.32,1.68),middle=bend(.76,2.50),distal=bend(1.,3.47);
    // The open fingers start in a shallow arch. In a closed pose the
    // knuckles roll forward and each fingertip settles against the palm.
    const auto pip=base+proximal*mix(length*.44,.042,grip);
    const auto dip=pip+middle*mix(length*.31,.029,grip);
    const auto tip=dip+distal*mix(length*.25,.021,grip);
    constexpr std::size_t segments=8;
    const auto ring=[&](Vec3 p,Vec3 axis,double scale) {
        return section<segments>(p,axis,cross(across,axis),radius*scale,.94*radius*scale);
    };
    const auto first=mesh.size();
    // Bury the end cap inside the palm even when the finger is tightly flexed.
    loft(mesh,std::array{ring(root,direction,.78),ring(base,bend(.32,.93),1.07),
        ring(base+(pip-base)*.73,proximal,.92),ring(pip,bend(.54,2.09),.98),
        ring(pip+(dip-pip)*.63,middle,.84),ring(dip,bend(.88,2.99),.87),
        ring(dip+(tip-dip)*.20,distal,.84),ring(dip+(tip-dip)*.66,distal,.82),
        ring(dip+(tip-dip)*.90,distal,.63),ring(tip,distal,.31)},
        std::array{knuckle,skin,skin,knuckle,skin,skin,skin,skin,skin});
    // Two dorsal facets form a curved nail flush with the fingertip.
    for(std::size_t r:{6u,7u}) for(std::size_t j=segments/4-1;j<=segments/4;++j) {
        const auto triangle=first+2*(r*segments+j);
        mesh[triangle].color=mesh[triangle+1].color=nail;
    }
}
void hand(std::vector<BodyFace>& mesh,const ExplorerPose& p,int i) {
    const auto& pose=p.hands[i];
    const auto wrist=p.wrist[i],fore=normalized(wrist-p.elbow[i]);
    const auto forward=pose.forward,back=pose.dorsal;
    const auto thumbSide=cross(back,forward)*(i ? 1. : -1.);
    const auto at=[&](double along,double across,double depth) {
        return wrist+forward*along+thumbSide*across+back*depth;
    };
    // The knuckles describe a shallow arch and the little finger starts
    // closer to the wrist. Each digit has its own metacarpal direction.
    struct Finger {double along,across,height,length,radius,splay;};
    constexpr std::array<Finger,4> fingers{{
        {.102,.031,.002,.080,.0105,.19},{.106,.010,.005,.088,.0107,.048},
        {.101,-.011,.004,.082,.0099,-.105},{.091,-.030,-.001,.068,.0089,-.30}}};
    // Narrow the palm towards the little finger and ease four shallow
    // ridges along the back of the hand into the knuckles.
    const auto palm=[&](double along,double width,double depth,double ridge) {
        auto ring=section<20>(at(along,0,0),forward,back,width,depth);
        for(auto& point:ring) {
            const double x=dot(point-wrist,thumbSide);
            point=point-forward*(.014*ridge*smoothstep(.005,.034,-x));
            if(dot(point-wrist,back)<=0) continue;
            for(const auto& f:fingers) {
                const double offset=std::abs(x-f.across*width/.044);
                point+=back*(ridge*.0025*(1-smoothstep(0,.0105,offset)));
            }
        }
        return ring;
    };
    loft(mesh,std::array{section<20>(wrist-fore*.017,fore,back,.030,.022),
        section<20>(wrist,normalized(fore+forward),back,.031,.022),
        palm(.026,.035,.021,0),palm(.061,.042,.018,.35),
        palm(.085,.044,.015,.75),palm(.097,.042,.013,1),palm(.104,.037,.009,1)},
        std::array{skin,skin,skin,skin,skin,skin});
    for(std::size_t j=0;j<fingers.size();++j) {
        const auto& f=fingers[j];
        const auto axis=normalized(forward+thumbSide*(f.splay*pose.spread));
        const auto base=at(mix(f.along,.103,pose.grip),f.across,mix(f.height,.001,pose.grip));
        digit(mesh,at(f.along-.027,f.across*.84,0),base,axis,back,
              f.length,f.radius,pose.curl[j+1],pose.grip);
    }
    // The fleshy heel of the thumb sits on the palm side of the wrist.
    const auto thumbDirection=normalized(forward*(.89-.42*pose.grip)+thumbSide*(.24+.51*pose.spread)-back*(.34+pose.grip*.96));
    const auto thumbBack=normalized(thumbSide-forward*.5+back*.39);
    const auto joint=at(.055,.032+.013*pose.spread+.006*pose.grip,-.014-.012*pose.grip);
    loft(mesh,std::array{section<10>(at(.010,.015,-.006),forward,back,.014,.011),
        section<10>(at(.037,.024,-.009),forward,back,.022,.017),
        section<10>(joint-thumbSide*.006,normalized(forward+thumbDirection),back,.020,.015),
        section<10>(joint+thumbDirection*.014,thumbDirection,back,.011,.010)},
        std::array{skin,skin,skin});
    digit(mesh,at(.037,.027,-.010),joint,thumbDirection,thumbBack,.064,.013,mix(pose.curl[0],1.56,pose.grip));
}
void boot(std::vector<BodyFace>& mesh,const BootPose& b) {
    const auto ring=[&](double y,double width,double heel,double toe,double lift) {
        std::array<Vec3,bootOutline.size()> r{};
        for(std::size_t j=0;j<r.size();++j) {
            const auto xy=bootOutline[j];const double z=xy[1]*(xy[1]<0 ? heel : toe);
            r[j]=b.sole+b.right*(xy[0]*width)+b.forward*z+b.normal*(y+lift*smoothstep(.03,.195,xy[1]));
        }
        return r;
    };
    loft(mesh,std::array{ring(0,1,1,1,0),ring(.025,1.01,1.01,1.01,.003),ring(.041,1.,1.,1.,.004),
        ring(.084,.96,.95,.95,.008),ring(.122,.90,.91,.65,-.014),ring(.158,.87,.85,.34,0),ring(.202,.88,.85,.31,0)},
        std::array{tread,welt,leather,leather,leather,welt});
}
}
void makeExplorerMesh(const ExplorerPose& p,std::vector<BodyFace>& mesh) {
    mesh.clear();if(!p.visible) return;mesh.reserve(6600);
    const auto hip=p.pelvis,chest=(p.shoulder[0]+p.shoulder[1])*.5;
    const auto back=cross(p.torsoRight,p.torsoUp);
    const auto attached=[&](Vec3 anchor,auto ring) {
        for(auto& v:ring) v=anchor+p.torsoRight*v.x+p.torsoUp*v.y+back*v.z;
        return ring;
    };
    const auto seat=[&](double y,double w,double d){return attached(hip,oval({0,y,0},w,d));};
    loft(mesh,std::array{seat(-.092,.167,.110),seat(0,.181,.133),seat(.112,.155,.112)},std::array{pants,pants});
    const auto jacketAt=[&](Vec3 anchor,double y,double z,double w,double d) {
        return attached(anchor,jacketRing({0,y,z},w,d));
    };
    loft(mesh,std::array{jacketAt(hip,.069,0,.181,.135),jacketAt(hip,.102,0,.189,.143),
        jacketAt(hip,.168,.003,.187,.149),jacketAt(chest,-.164,-.010,.209,.161),
        jacketAt(chest,-.052,0,.243,.158),jacketAt(chest,.003,.005,.202,.123),
        jacketAt(chest,.040,.009,.092,.084),jacketAt(chest,.057,.012,.087,.079)},
        std::array{rib,jacket,jacket,jacket,jacket,jacket,rib},false,9);
    for(int i=0;i<2;++i) {
        const auto a=p.ankle[i],k=p.knee[i],h=p.hip[i];
        const auto lower=normalized(k-a),upper=normalized(h-k),bend=normalized(upper+lower);
        loft(mesh,std::array{oval(a+lower*.060,.070,.075,lower),oval(a+lower*.085,.081,.086,lower),
            oval(a+(k-a)*.53,.079,.089,lower),oval(k-lower*.065,.073,.082,bend),oval(k,.081,.085,bend),
            oval(k+(h-k)*.57,.092,.106,upper),oval(h,.100,.121,upper)},
            std::array{denim,pants,pants,pants,pants,pants});
        boot(mesh,p.boots[i]);
        const auto s=p.shoulder[i],e=p.elbow[i],w=p.wrist[i];
        const auto fore=normalized(e-w),arm=normalized(s-e),elbow=normalized(fore+arm);
        // All sleeve sections share the elbow hinge. Using the world X axis
        // here would twist the sleeve when the arm crosses the chest.
        const auto hinge=normalized(cross(fore,arm));
        const auto sleeve=[&](Vec3 center,double width,double depth,Vec3 axis) {
            return section<12>(center,axis,cross(hinge,axis),width,depth);
        };
        loft(mesh,std::array{sleeve(w-fore*.006,.041,.039,fore),sleeve(w+fore*.006,.043,.042,fore),
            sleeve(w+fore*.046,.046,.045,fore),sleeve(w+fore*.057,.055,.056,fore),
            sleeve(w+fore*.083,.056,.058,fore),sleeve(e-fore*.096,.068,.068,fore),
            sleeve(e+(arm-fore)*.014,.074,.079,elbow),sleeve(e+arm*.098,.076,.077,arm),
            sleeve(e+(s-e)*.62,.079,.083,arm),sleeve(s-arm*.017,.078,.084,arm),sleeve(s+arm*.032,.049,.058,arm)},
            std::array{rib,rib,rib,jacket,jacket,jacket,jacket,jacket,jacket,jacket});
        hand(mesh,p,i);
    }
    // A complete neck and head cast the explorer's shadow in first person.
    const auto head=[&](double y,double z,double w,double d){return attached(chest,oval({0,y,z},w,d));};
    loft(mesh,std::array{head(.035,.012,.069,.069),head(.122,-.035,.066,.071),
        head(.165,-.059,.073,.096),head(.247,-.048,.092,.115),head(.330,-.037,.095,.111),
        head(.388,-.031,.080,.091),head(.416,-.029,.047,.054)},
        std::array{skin,skin,skin,skin,skin,skin},true);
    appendSwordMesh(p,mesh);
}
}
