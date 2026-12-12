#include "planet/explorer_body.hpp"
#include <initializer_list>

namespace planet {
namespace {
constexpr Color hide{.255f,.101f,.050f},wrap{.40f,.166f,.068f},cord{.56f,.28f,.112f},
    seam{.126f,.056f,.030f},patina{.11f,.312f,.255f},inlay{.095f,.48f,.43f},
    bronze{.76f,.422f,.148f},shadow{.425f,.205f,.065f},gold{.97f,.696f,.303f},
    light{1.f,.831f,.52f},amber{.89f,.56f,.226f};
struct Slice {double t,width,depth; Color color;};

// Flat facets keep the ridges visible under a moving light. All surfaces
// (including the recessed scabbard mouth) are part of the body shadow.
struct Ornament {
    std::vector<BodyFace>& mesh;
    BodyMaterial material=BodyMaterial::Leather;
    void triangle(Vec3 a,Vec3 b,Vec3 c,Color color) {
        const auto n=normalized(cross(b-a,c-a));
        mesh.push_back({{BodyVertex{a,n},BodyVertex{b,n},BodyVertex{c,n}},color,false,material});
    }
    void panel(Vec3 a,Vec3 b,Vec3 c,Vec3 d,Color color) {
        triangle(a,b,c,color);triangle(a,c,d,color);
    }
    template<std::size_t N=12>
    void spindle(const PropFrame& f,std::initializer_list<Slice> profile) {
        static const auto circle=[] {
            std::array<Vec3,N> points;
            for(std::size_t j=0;j<N;++j) {
                const double t=tau*static_cast<double>(j)/N;
                points[j]={std::cos(t),std::sin(t),0};
            }
            return points;
        }();
        std::array<Vec3,N> last{},ring;
        for(auto s=profile.begin();s!=profile.end();++s) {
            for(std::size_t j=0;j<N;++j) ring[j]=f.at(s->t,circle[j].x*s->width,circle[j].y*s->depth);
            for(std::size_t j=0;j<N;++j) {
                const auto k=(j+1)%N;
                if(s==profile.begin()) triangle(f.at(s->t),ring[j],ring[k],s->color);
                else panel(last[j],ring[j],ring[k],last[k],s->color);
                if(s+1==profile.end()) triangle(f.at(s->t),ring[k],ring[j],s->color);
            }
            last=ring;
        }
    }
    void band(const PropFrame& f,double t,double r,double h,double length) {
        spindle(f,{{t,r*.93,h*.92,shadow},{t+.003,r,h,light},{t+length-.003,r,h,bronze},
                   {t+length,r*.94,h*.94,shadow}});
    }
    // A leaf silhouette with a raised spine and two different warm tones
    // on the flanks. The narrow polished borders catch the light in motion.
    void leaf(const PropFrame& f) {
        constexpr std::array<double,8> u{-1,-.79,-.20,-.072,0,.072,.20,.79};
        constexpr std::array<double,8> v{0,.42,.69,.95,1.,.95,.69,.42};
        constexpr std::array tones{light,bronze,shadow,gold,amber,shadow,amber,light};
        constexpr std::array<double,8> t{0,.035,.105,.21,.31,.382,.44,.475};
        constexpr std::array<double,8> w{.031,.028,.022,.023,.028,.026,.017,.0075};
        const auto point=[&](std::size_t i,std::size_t j,double side) {
            return f.at(t[i],side*w[i]*(j==u.size()?1.:u[j]),
                        side*(.009-.008*t[i])*(j==v.size()?0.:v[j]));
        };
        for(double side:{-1.,1.}) for(std::size_t j=0;j<u.size();++j) {
            for(std::size_t i=1;i<t.size();++i)
                panel(point(i-1,j,side),point(i-1,j+1,side),point(i,j+1,side),point(i,j,side),tones[j]);
            triangle(point(t.size()-1,j,side),point(t.size()-1,j+1,side),f.at(SwordPose::extent),tones[j]);
            triangle(point(0,j+1,side),point(0,j,side),f.origin,shadow);
        }
    }
};
}

void appendSwordMesh(const ExplorerPose& p,std::vector<BodyFace>& mesh) {
    const auto& sheath=p.gear.scabbard;
    const auto& sword=p.gear.sword;
    const PropFrame belt{p.pelvis+p.torsoUp*.117,p.torsoUp,p.torsoRight};
    Ornament shape{mesh};
    shape.spindle<20>(belt,{{-.032,.197,.154,seam},{-.026,.201,.157,cord},
        {.023,.201,.157,hide},{.029,.198,.155,wrap}});
    const auto loop=belt.at(0,-.17,-.081),end=sheath.at(.082);
    const auto strapAxis=normalized(end-loop);
    const PropFrame strap{loop,strapAxis,normalized(cross(strapAxis,p.torsoRight))};
    shape.spindle<8>(strap,{{0,.026,.015,wrap},{length(end-loop),.022,.011,wrap}});
    shape.spindle(sheath,{{.044,.035,.012,seam},{0,.035,.012,seam},{0,.043,.022,seam},
        {.044,.043,.022,wrap},{.20,.039,.019,hide},{.37,.039,.018,hide},
        {.462,.026,.015,hide},{.508,.009,.008,wrap}});
    for(double t:{.044,.071,.405}) {
        const double r=t>.4 ? .036 : .044;
        shape.spindle(sheath,{{t,r,.022,seam},{t+.004,r,.023,cord},{t+.011,r,.022,wrap}});
    }
    shape.spindle(sword,{{-.165,.019,.016,seam},{-.098,.017,.015,hide},{-.024,.020,.016,wrap}});
    for(int j=0;j<8;++j) {
        const double t=-.153+.015*j;
        shape.spindle<8>(sword,{{t,.019,.016,hide},{t+.004,.020,.017,cord},{t+.013,.019,.016,wrap}});
    }

    // Keep all polished pieces together for a single material change.
    shape.material=BodyMaterial::Bronze;
    const PropFrame buckle{belt.at(0,0,-.15),-belt.normal(),p.torsoRight};
    shape.spindle<8>(buckle,{{0,.042,.031,shadow},{.012,.042,.031,bronze},{.016,.035,.026,gold},
        {.018,.028,.020,patina},{.021,.012,.010,amber}});
    shape.spindle(sheath,{{.017,.036,.013,shadow},{-.001,.036,.013,shadow},{-.002,.047,.025,gold},
        {.005,.047,.025,bronze},{.013,.045,.024,shadow},{.026,.045,.024,bronze},{.032,.043,.022,gold}});
    shape.band(sheath,.093,.044,.023,.014);
    shape.spindle(sheath,{{.44,.032,.018,shadow},{.448,.032,.019,gold},{.492,.021,.015,bronze},
        {.518,.009,.008,amber},{.521,.005,.005,gold}});
    shape.spindle(sword,{{-.201,.013,.012,amber},{-.194,.030,.023,gold},{-.182,.036,.027,bronze},
        {-.174,.035,.026,patina},{-.165,.024,.019,amber},{-.153,.020,.017,shadow}});
    shape.band(sword,-.045,.023,.019,.016);
    shape.spindle(sword,{{-.037,.024,.018,bronze},{-.027,.047,.021,amber},{-.018,.061,.022,gold},
        {-.009,.063,.020,bronze},{-.005,.048,.017,shadow},{0,.031,.012,amber}});
    for(double side:{-1.,1.}) {
        const PropFrame disc{sword.at(-.016,0,.016*side),sword.normal()*side,sword.across};
        shape.spindle(disc,{{0,.023,.023,bronze},{.007,.023,.023,gold},{.009,.019,.019,shadow},
            {.011,.015,.015,patina},{.014,.009,.009,inlay},{.016,.004,.004,light}});
        for(double x:{-.039,.039})
            shape.spindle<8>({sword.at(-.017,x,.013*side),disc.axis,disc.across},
                {{0,.006,.006,shadow},{.005,.005,.005,gold},{.008,.002,.002,light}});
    }
    if(p.gear.phase>SwordPose::leaveCase) shape.leaf(sword);
}
}
