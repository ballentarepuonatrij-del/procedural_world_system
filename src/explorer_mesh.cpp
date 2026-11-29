#include "planet/explorer_body.hpp"

namespace planet {
namespace {
constexpr Color jacket{.13f,.285f,.185f},rib{.095f,.215f,.142f},pants{.17f,.295f,.49f},
    denim{.135f,.23f,.385f},leather{.37f,.216f,.115f},welt{.232f,.133f,.077f},
    tread{.15f,.098f,.067f},skin{.69f,.465f,.325f};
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
    mesh.clear();if(!p.visible) return;mesh.reserve(1850);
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
        const double side=i ? 1. : -1.;
        const auto a=p.ankle[i],k=p.knee[i],h=p.hip[i];
        const auto lower=normalized(k-a),upper=normalized(h-k),bend=normalized(upper+lower);
        loft(mesh,std::array{oval(a+lower*.060,.070,.075,lower),oval(a+lower*.085,.081,.086,lower),
            oval(a+(k-a)*.53,.079,.089,lower),oval(k-lower*.065,.073,.082,bend),oval(k,.081,.085,bend),
            oval(k+(h-k)*.57,.092,.106,upper),oval(h,.100,.121,upper)},
            std::array{denim,pants,pants,pants,pants,pants});
        boot(mesh,p.boots[i]);
        const auto s=p.shoulder[i],e=p.elbow[i],w=p.wrist[i];
        const auto fore=normalized(e-w),arm=normalized(s-e),elbow=normalized(fore+arm);
        loft(mesh,std::array{oval(w,.046,.049,fore),oval(w+fore*.037,.051,.054,fore),
            oval(w+(e-w)*.51,.062,.066,fore),oval(e,.073,.074,elbow),
            oval(e+(s-e)*.62,.079,.083,arm),oval(s-arm*.017,.078,.084,arm),oval(s+arm*.032,.049,.058,arm)},
            std::array{rib,jacket,jacket,jacket,jacket,jacket});
        const auto palm=w-fore*.080;
        loft(mesh,std::array{oval(w-fore*.150+Vec3{-side*.007,0,-.006},.019,.039,fore),
            oval(palm,.035,.051,fore),oval(w-fore*.034,.032,.046,fore),oval(w+fore*.009,.033,.039,fore)},
            std::array{skin,skin,skin});
        const auto thumb=palm+Vec3{-side*.021,.013,-.032};
        loft(mesh,std::array{oval(thumb-fore*.043,.015,.019,fore),oval(thumb,.021,.024,fore),
            oval(thumb+fore*.034,.017,.019,fore)},std::array{skin,skin});
    }
    // A complete neck and head cast the explorer's shadow in first person.
    const auto head=[&](double y,double z,double w,double d){return attached(chest,oval({0,y,z},w,d));};
    loft(mesh,std::array{head(.035,.012,.069,.069),head(.122,-.035,.066,.071),
        head(.165,-.059,.073,.096),head(.247,-.048,.092,.115),head(.330,-.037,.095,.111),
        head(.388,-.031,.080,.091),head(.416,-.029,.047,.054)},
        std::array{skin,skin,skin,skin,skin,skin},true);
}
}
