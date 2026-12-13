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
// The knuckles describe a shallow arch and the little finger starts
// closer to the wrist. Each digit has its own metacarpal direction.
struct Finger {
    double along,across,height,length,radius,splay;
    double closedAlong,closedHeight;
    Vec3 flexion; // Angles of the three segments relative to the metacarpal.
};
constexpr std::array<Finger,4> fingers{{
    {.102, .031, .002,.083,.0105, .190,.104,-.003,{1.66,2.38,3.26}},
    {.106, .010, .005,.092,.0107, .048,.105,-.002,{1.65,2.48,3.42}},
    {.101,-.011, .004,.088,.0099,-.105,.104,-.003,{1.65,2.43,3.36}},
    {.091,-.030,-.001,.074,.0085,-.300,.100,-.006,{1.62,2.32,3.24}}}};
FingerPose fingerPose(Vec3 root,Vec3 base,Vec3 direction,Vec3 dorsal,
                      double length,double radius,double curl,double grip=0,Vec3 flexion={}) {
    const auto across=normalized(cross(direction,dorsal));
    const auto back=cross(across,direction);
    const auto bend=[&](double t,double closed) {
        const double a=mix(t*curl,closed,grip);
        return direction*std::cos(a)-back*std::sin(a);
    };
    const auto proximal=bend(.32,flexion.x),middle=bend(.76,flexion.y),distal=bend(1.,flexion.z);
    // Flexion rotates the three phalanges without changing their lengths.
    const auto pip=base+proximal*(length*.43);
    const auto dip=pip+middle*(length*.34);
    const auto tip=dip+distal*(length*.23);

    const auto metacarpal=normalized(base-root);
    return {base,pip,dip,tip,root,metacarpal,normalized(metacarpal+proximal),across,radius};
}
struct HandFrame {
    Vec3 wrist,forward,back,thumbSide;
    HandFrame(const ExplorerPose& p,int i) : wrist(p.wrist[i]),forward(p.hands[i].forward),
        back(p.hands[i].dorsal),thumbSide(cross(back,forward)*(i ? 1. : -1.)) {}
    Vec3 at(double along,double across,double depth) const {
        return wrist+forward*along+thumbSide*across+back*depth;
    }
};
}

std::array<FingerPose,5> poseFingers(const ExplorerPose& p,int i) {
    std::array<FingerPose,5> result;
    const auto& pose=p.hands[i];
    const HandFrame frame(p,i);
    const auto& [wrist,forward,back,thumbSide]=frame;
    for(std::size_t j=0;j<fingers.size();++j) {
        const auto& f=fingers[j];
        const auto axis=normalized(forward+thumbSide*(f.splay*pose.spread));
        const auto base=frame.at(mix(f.along,f.closedAlong,pose.grip),f.across,mix(f.height,f.closedHeight,pose.grip));
        result[j+1]=fingerPose(frame.at(f.along-.027,f.across*.84,0),base,axis,back,
                               f.length,f.radius,pose.curl[j+1],pose.grip,f.flexion);
    }
    // Oppose the thumb from the heel of the palm. Its bending plane rotates
    // with the base so the pad moves around the outside of the curled fingers.
    const double g=pose.grip;
    const auto thumbDirection=normalized(forward*mix(.89,-.62,g)+thumbSide*(.24+.51*pose.spread+.15*g)
                                         -back*mix(.34,.68,g));
    const auto thumbBack=normalized(thumbSide*mix(1.,.63,g)-forward*mix(.5,.35,g)+back*mix(.39,.69,g));
    const auto joint=frame.at(.055-.003*g,.032+.013*pose.spread+.008*g,-.014-.002*g);
    result[0]=fingerPose(frame.at(.037,.027,-.010),joint,thumbDirection,thumbBack,.064,.013,mix(pose.curl[0],1.70,g));
    return result;
}

namespace {
void digit(std::vector<BodyFace>& mesh,const FingerPose& f) {
    const auto& [base,pip,dip,tip,root,rootAxis,baseAxis,across,radius]=f;
    const auto proximal=normalized(pip-base),middle=normalized(dip-pip),distal=normalized(tip-dip);
    constexpr std::size_t segments=8;
    const auto ring=[&](Vec3 p,Vec3 axis,double scale) {
        return section<segments>(p,axis,cross(across,axis),radius*scale,.94*radius*scale);
    };
    const auto first=mesh.size();
    // Bury the end cap inside the palm even when the finger is tightly flexed.
    loft(mesh,std::array{ring(root,rootAxis,.78),ring(base,baseAxis,1.07),
        ring(base+(pip-base)*.73,proximal,.92),ring(pip,normalized(proximal+middle),.98),
        ring(pip+(dip-pip)*.63,middle,.84),ring(dip,normalized(middle+distal),.87),
        ring(dip+(tip-dip)*.26,distal,.84),ring(dip+(tip-dip)*.66,distal,.82),
        ring(dip+(tip-dip)*.90,distal,.63),ring(tip,distal,.31)},
        std::array{knuckle,skin,skin,knuckle,skin,skin,skin,skin,skin});
    // Two dorsal facets form a curved nail flush with the fingertip.
    for(std::size_t r:{6u,7u}) for(std::size_t j=segments/4-1;j<=segments/4;++j) {
        const auto triangle=first+2*(r*segments+j);
        mesh[triangle].color=mesh[triangle+1].color=nail;
    }
}
void hand(std::vector<BodyFace>& mesh,const ExplorerPose& p,int i) {
    const HandFrame frame(p,i);
    const auto& [wrist,forward,back,thumbSide]=frame;
    const auto fore=normalized(wrist-p.elbow[i]);
    // Narrow the palm towards the little finger and ease four shallow
    // ridges along the back of the hand into the knuckles.
    const auto palm=[&](double along,double width,double depth,double ridge) {
        auto ring=section<20>(frame.at(along,0,0),forward,back,width,depth);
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
    const auto digits=poseFingers(p,i);
    for(std::size_t j=1;j<digits.size();++j) digit(mesh,digits[j]);
    const auto& thumb=digits[0];
    const auto joint=thumb.base,pad=thumb.baseAxis;
    loft(mesh,std::array{section<10>(frame.at(.010,.015,-.006),forward,back,.014,.011),
        section<10>(frame.at(.037,.024,-.009),forward,back,.022,.017),
        section<10>(joint-thumbSide*.006,normalized(forward+pad),back,.020,.015),
        section<10>(joint+pad*.014,pad,back,.011,.010)},
        std::array{skin,skin,skin});
    digit(mesh,thumb);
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

constexpr Color madder{.68f,.18f,.095f},hem{.38f,.072f,.044f},linen{.92f,.72f,.41f},
    brass{.93f,.57f,.19f},wool{.30f,.223f,.16f};
void opponentHead(std::vector<BodyFace>& mesh,Vec3 chest) {
    constexpr Color hair{.15f,.083f,.052f},lock{.22f,.122f,.064f},brow{.092f,.050f,.034f},
        eye{.86f,.76f,.61f},lip{.51f,.245f,.168f};
    const auto origin=chest+Vec3{0,0,-.045};
    const auto cut=[&](double y,double z,double w,double d){return oval(origin+Vec3{0,y,z},w,d);};
    loft(mesh,std::array{cut(.011,.050,.073,.070),cut(.120,.023,.059,.059),
        cut(.148,-.004,.077,.096),cut(.204,-.004,.090,.105),cut(.228,.000,.088,.103),
        cut(.249,-.002,.092,.109),cut(.311,.008,.088,.101),cut(.351,.016,.063,.071)},
        std::array{skin,skin,skin,skin,skin,skin,skin},true);
    // The bridge and tip have separate sections so the profile reads from the side.
    loft(mesh,std::array{cut(.177,-.108,.014,.010),cut(.189,-.115,.019,.022),
        cut(.202,-.113,.012,.022),cut(.246,-.105,.010,.008)},std::array{knuckle,skin,skin},true);
    const auto detail=[&](Vec3 p,double w,double h,double d,Color c,double tilt=0.) {
        const auto band=[&](double level,double scale) {
            auto ring=oval(origin+p+Vec3{0,level*h,0},w*scale,d*scale);
            for(auto& v:ring) v.y+=(v.x-origin.x-p.x)*tilt;
            return ring;
        };
        loft(mesh,std::array{band(-1,.35),band(0,1),band(1,.35)},std::array{c,c},true);
    };
    for(double side:{-1.,1.}) {
        detail({side*.088,.201,.002},.016,.036,.023,knuckle);
        detail({side*.035,.224,-.095},.019,.0065,.008,eye,side*.08);
        detail({side*.036,.225,-.102},.006,.006,.003,brow);
        detail({side*.037,.242,-.102},.026,.005,.009,brow,side*.086);
    }
    // Raise the sides of the beard towards the ears, leaving the cheeks clear.
    auto cheeks=cut(.163,-.009,.088,.104);
    for(auto& v:cheeks) v.y+=.078*smoothstep(.054,.09,std::abs(v.x-origin.x));
    loft(mesh,std::array{cut(.079,-.055,.035,.038),cut(.106,-.035,.069,.077),
        cut(.144,-.016,.086,.102),cheeks},std::array{hair,lock,hair},true);
    detail({0,.150,-.117},.027,.005,.004,lip);
    for(double side:{-1.,1.}) detail({side*.021,.164,-.113},.025,.010,.010,hair,-side*.22);
    auto nape=cut(.267,.014,.100,.121);
    for(auto& v:nape) v.y-=.151*smoothstep(-.075,.062,v.z-origin.z);
    loft(mesh,std::array{nape,cut(.273,.010,.102,.127),cut(.281,.010,.103,.128),
        cut(.300,.010,.102,.126),cut(.306,.010,.101,.125),cut(.327,.011,.097,.119),
        cut(.355,.018,.079,.094),cut(.373,.024,.044,.058)},
        std::array{hair,hem,brass,hem,hair,lock,hair},true);
}
void tunic(std::vector<BodyFace>& mesh,Vec3 hip,Vec3 chest) {
    // Let the lower edge follow the forward bend of the thighs on a slope.
    const auto waist=[&](double y,double w,double d) {
        return oval(hip+Vec3{0,y,-.040*smoothstep(0,.17,-y)},w,d);
    };
    const auto top=[&](double y,double w,double d){return oval(chest+Vec3{0,y,0},w,d);};
    loft(mesh,std::array{waist(-.168,.244,.204),waist(-.155,.244,.203),waist(-.141,.241,.201),
        waist(-.129,.239,.199),waist(-.018,.218,.180),waist(.077,.179,.137),
        waist(.088,.185,.144),waist(.149,.185,.144),waist(.160,.178,.139),
        top(-.228,.197,.154),top(-.106,.227,.157),top(-.031,.247,.155),
        top(.016,.220,.124),top(.037,.131,.102),top(.043,.112,.096),top(.052,.085,.081)},
        std::array{hem,linen,hem,madder,madder,brass,welt,brass,madder,madder,madder,madder,madder,hem,linen});
    // Small stamped discs on the belt and at the shoulder.
    const auto clasp=[&](Vec3 p,double r) {
        const auto disc=[&](double z,double width) {
            return section<12>(p+Vec3{0,0,z},{0,0,-1},vertical,r*width,r*width);
        };
        loft(mesh,std::array{disc(.018,.85),disc(0,1),disc(-.006,.82),disc(-.009,.62),disc(-.014,.29)},
            std::array{leather,brass,welt,brass});
    };
    clasp(hip+Vec3{0,.118,-.145},.048);
    clasp(chest+Vec3{-.134,-.050,-.132},.038);
}
}
void makeExplorerMesh(const ExplorerPose& p,std::vector<BodyFace>& mesh,BodyStyle style) {
    mesh.clear();if(!p.visible) return;mesh.reserve(6600);
    const bool opponent=style==BodyStyle::Opponent;
    const auto hip=p.pelvis,chest=(p.shoulder[0]+p.shoulder[1])*.5;
    const auto back=cross(p.torsoRight,p.torsoUp);
    const auto attached=[&](Vec3 anchor,auto ring) {
        for(auto& v:ring) v=anchor+p.torsoRight*v.x+p.torsoUp*v.y+back*v.z;
        return ring;
    };
    const auto seat=[&](double y,double w,double d){return attached(hip,oval({0,y,0},w,d));};
    const Color cloth=opponent ? wool : pants;
    loft(mesh,std::array{seat(-.092,.167,.110),seat(0,.181,.133),seat(.112,.155,.112)},std::array{cloth,cloth});
    const auto jacketAt=[&](Vec3 anchor,double y,double z,double w,double d) {
        return attached(anchor,jacketRing({0,y,z},w,d));
    };
    if(opponent) tunic(mesh,hip,chest);
    else loft(mesh,std::array{jacketAt(hip,.069,0,.181,.135),jacketAt(hip,.102,0,.189,.143),
        jacketAt(hip,.168,.003,.187,.149),jacketAt(chest,-.164,-.010,.209,.161),
        jacketAt(chest,-.052,0,.243,.158),jacketAt(chest,.003,.005,.202,.123),
        jacketAt(chest,.040,.009,.092,.084),jacketAt(chest,.057,.012,.087,.079)},
        std::array{rib,jacket,jacket,jacket,jacket,jacket,rib},false,9);
    for(int i=0;i<2;++i) {
        const auto a=p.ankle[i],k=p.knee[i],h=p.hip[i];
        const auto lower=normalized(k-a),upper=normalized(h-k),bend=normalized(upper+lower);
        loft(mesh,std::array{oval(a+lower*.060,.070,.075,lower),oval(a+lower*.085,.081,.086,lower),
            oval(a+(k-a)*.53,.079,.089,lower),oval(k-lower*.065,.073,.082,bend),oval(k,.081,.085,bend),
            oval(k+(h-k)*.57,.092,.106,upper),oval(h,opponent ? .077 : .100,opponent ? .087 : .121,upper)},
            std::array{opponent ? welt : denim,cloth,cloth,cloth,cloth,cloth});
        boot(mesh,p.boots[i]);
        const auto s=p.shoulder[i],e=p.elbow[i],w=p.wrist[i];
        const auto fore=normalized(e-w),arm=normalized(s-e),elbow=normalized(fore+arm);
        // All sleeve sections share the elbow hinge. Using the world X axis
        // here would twist the sleeve when the arm crosses the chest.
        const auto hinge=normalized(cross(fore,arm));
        const auto sleeve=[&](Vec3 center,double width,double depth,Vec3 axis) {
            return section<12>(center,axis,cross(hinge,axis),width,depth);
        };
        if(opponent) {
            loft(mesh,std::array{sleeve(w-fore*.006,.032,.026,fore),sleeve(w+fore*.015,.038,.033,fore),
                sleeve(w+fore*.023,.041,.036,fore),sleeve(w+fore*.092,.048,.045,fore),
                sleeve(w+fore*.100,.048,.045,fore),sleeve(e-fore*.088,.055,.055,fore),
                sleeve(e,.053,.054,elbow),sleeve(e+arm*.088,.067,.067,arm)},
                std::array{skin,brass,welt,brass,skin,skin,skin});
            loft(mesh,std::array{sleeve(e+arm*.060,.087,.089,arm),sleeve(e+arm*.073,.087,.089,arm),
                sleeve(e+arm*.087,.087,.089,arm),sleeve(s-arm*.060,.085,.092,arm),
                sleeve(s-arm*.026,.071,.082,arm),sleeve(s+arm*.003,.056,.067,arm),
                sleeve(s+arm*.020+Vec3{i ? -.035 : .035,0,0},.030,.043,arm)},
                std::array{hem,linen,madder,madder,madder,madder});
        } else loft(mesh,std::array{sleeve(w-fore*.006,.041,.039,fore),sleeve(w+fore*.006,.043,.042,fore),
            sleeve(w+fore*.046,.046,.045,fore),sleeve(w+fore*.057,.055,.056,fore),
            sleeve(w+fore*.083,.056,.058,fore),sleeve(e-fore*.096,.068,.068,fore),
            sleeve(e+(arm-fore)*.014,.074,.079,elbow),sleeve(e+arm*.098,.076,.077,arm),
            sleeve(e+(s-e)*.62,.079,.083,arm),sleeve(s-arm*.017,.078,.084,arm),sleeve(s+arm*.032,.049,.058,arm)},
            std::array{rib,rib,rib,jacket,jacket,jacket,jacket,jacket,jacket,jacket});
        hand(mesh,p,i);
    }
    if(opponent) {opponentHead(mesh,chest);return;}
    // A complete neck and head cast the explorer's shadow in first person.
    const auto head=[&](double y,double z,double w,double d){return attached(chest,oval({0,y,z},w,d));};
    loft(mesh,std::array{head(.035,.012,.069,.069),head(.122,-.035,.066,.071),
        head(.165,-.059,.073,.096),head(.247,-.048,.092,.115),head(.330,-.037,.095,.111),
        head(.388,-.031,.080,.091),head(.416,-.029,.047,.054)},
        std::array{skin,skin,skin,skin,skin,skin},true);
    appendSwordMesh(p,mesh);
}
}
