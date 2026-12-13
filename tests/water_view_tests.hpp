void registerWaterViewTests() {
    test("water_view","Crosshair classifies ice at the visible point and can see the underside",[] {
        for(bool below:{true,false}) for(double x:{.1,.8}) {
            const double side=below ? -1. : 1.;
            SurfaceRay ray({x,side,.05},{0,-side,0},.08);
            ray.consider({0,0,0},{1,0,0},{0,0,1},SurfaceKind::Water,0,{0,1,0});
            require(ray.closest() && ray.closest()->kind==(x<.5 ? SurfaceKind::Water : SurfaceKind::Ice),"Interpolate cover");
            near(ray.closest()->normal.y,side,1e-12,"Normal is oriented towards the camera");
        }
    });
    test("water_view","Shore phase matches the sinusoid across quadrants and large offsets",[] {
        ShoreWaves shore{};shore.height=.4;shore.origin={1,0,0};
        auto& band=shore.bands[0];band.weight=1;band.previousCos=std::cos(.72);band.previousSin=std::sin(.72);
        const double amplitude=ShoreWaves::amplitude(shore.height,true);
        for(double origin:{-2e7,-1e5,-tau,0.,tau,1e5,2e7}) for(int i=-75;i<=75;++i) {
            const double phase=origin+i*.0191;band.phase=phase;
            const auto water=shore.sample(shore.origin,0,true,0,1,2);
            near(water.rise,amplitude*std::sin(phase),2e-9,"Crest and trough keep their phase");
            near(water.previousRise,amplitude*std::max(std::sin(phase),std::sin(phase-.72)-.10),2e-9,"Retreat uses the previous phase");
            near(water.foam,.35+.65*smoothstep(-.55,.65,std::cos(phase)),2e-9,"Foam follows phase velocity");
        }
    });
    test("water_view","Frustum retains crossing triangles and rejects shared outside planes",[] {
        ViewFrustum view({},Vec3{0,0,-1},Vec3{0,1,0},pi/2,1,1,100);
        require(view.outside({0,0,-10})==0,"Visible point");
        const std::array points{Vec3{-11,0,-10},Vec3{11,0,-10},Vec3{0,-11,-10},Vec3{0,11,-10},Vec3{0,0,1},Vec3{0,0,-101}};
        for(std::size_t i=0;i<points.size();++i) require((view.outside(points[i])&(1U<<i))!=0,"Each clipping plane rejects its exterior");
        const auto a=view.outside({-30,-15,-10}),b=view.outside({30,-15,-10}),c=view.outside({0,30,-10});
        require(a && b && c && !(a&b&c),"Triangle crossing the entire viewport survives even with every vertex outside");
        require((view.outside({-20,0,-10})&view.outside({-21,1,-10})&view.outside({-22,-1,-10}))!=0,"Invisible triangle rejected");
        require(view.outside({11,0,-10},1)==0,"Possible displacement across the edge prevents premature culling");
        require(view.outside({0,0,-.5},.6)==0,"Wave may cross the near plane");
    });
    test("water_view","View basis handles moving cameras tall windows poles and look directions",[] {
        const Vec3 eye{510,1400,-220},forward=normalized(Vec3{.3,-.8,.4}),up{0,1,0};
        ViewFrustum a(eye,forward,up,radians(72),1.6,.08,400000);
        const Vec3 shift{7500,-5300,1980};ViewFrustum b(eye+shift,forward,up,radians(72),1.6,.08,400000);
        for(int i=0;i<1000;++i) {
            const auto p=eye+point(i,1000)*400;
            require(a.outside(p)==b.outside(p+shift),"Translation preserves the view volume");
        }
        for(auto observer:{Vec3{0,1,0},Vec3{0,-1,0},direction(.4,pi)}) {
            const auto right=east(observer),forwardAtPole=north(observer);
            ViewFrustum v({},forwardAtPole,observer,radians(72),.5,.25,100);
            require(v.outside(forwardAtPole*10)==0,"Polar camera looks along its tangent");
            require(v.outside(forwardAtPole*10+right*8)!=0,"Portrait viewport has a narrow horizontal field");
        }
        bool rejected=false;try {ViewFrustum bad({},Vec3{0,0,1},Vec3{0,1,0},pi/2,0,1,100);}catch(const std::invalid_argument&) {rejected=true;}
        require(rejected,"Invalid projection rejected");
    });
    test("water_view","Wave displacement bound covers every resolved spectrum and depth",[] {
        World world;const auto p=world.findCoast().lookToward;Weather weather(world,p,79*86400);
        for(double speed:{0.,4.,15.,40.}) {
            WaterMotion motion(world,p);motion.setWindExperiment(speed);motion.synchronize(world,weather,p);
            const double bound=motion.displacementBound();
            for(int i=0;i<40;++i) {
                motion.advanceClock(.39);const auto q=normalized(p+east(p)*((i-20)*3/world.config().radius));
                for(bool ocean:{false,true}) for(double depth:{.01,.2,3.,500.}) for(double wavelength:{0.,4.,16.,48.,72.,150.,320.,560.})
                    require(std::abs(motion.waves(q,depth,ocean,wavelength).height)<=bound+1e-12,"Conservative bound covers phase filtering and shallow water");
            }
        }
    });
    test("water_view","Cached water retains dry shoreline neighbours and distinct water bodies",[] {
        World world;const auto p=world.findLand();Hydrology water(world,p);
        std::array<SurfaceWaterVertex,6> vertices{};
        for(auto& v:vertices) {v.up=p;v.available=true;v.spacing=2;v.altitude=10;}
        vertices[0].altitude=-5; // sea
        vertices[1].inland=true;vertices[1].level=12; // lake
        vertices[2].inland=true;vertices[2].level=9; // dry shore
        vertices[3].river=true;vertices[3].altitude=-10; // separate river ribbon
        vertices[4].inland=true;vertices[4].level=10;
        vertices[5].inland=true;vertices[5].level=9;
        const std::array triangles{std::array<std::size_t,3>{0,1,2},std::array<std::size_t,3>{3,4,5}};
        WaterSurfaceCache cache;cache.update(world,water,vertices,triangles,p,east(p),-north(p));
        require(cache.points()[0].ocean && !cache.points()[1].ocean,"Ocean and lake use different levels");
        near(cache.points()[0].depth,5,0,"Sea depth");near(cache.points()[1].depth,2,0,"Lake depth");near(cache.points()[2].depth,-1,0,"Dry shore signed depth");
        require(cache.points()[3].depth<0,"River is not also drawn as lake/sea water");
        require(cache.wetTriangles()==std::vector<std::size_t>{0},"Completely dry and river-only triangle skipped");
        require(cache.wetVertices()==std::vector<std::size_t>({0,1,2}),"Dry shore neighbour retained for clipping");
        near(cache.points()[1].base.y,12,1e-8,"Lake vertices sit on the shared water level");
        require(!cache.update(world,water,vertices,triangles,p,east(p),-north(p)) && cache.rebuilds()==1,"Stationary water is sampled once");
    });
    test("water_view","Connected dry beach cells follow the shore and retain the intervening sill",[] {
        World world;world.modules().set(Module::Ice,false);
        const auto p=world.findLand();Hydrology water(world,p);
        constexpr std::size_t columns=16;
        std::array<SurfaceWaterVertex,columns*2> vertices{};
        std::vector<std::array<std::size_t,3>> triangles;
        for(std::size_t x=0;x<columns;++x) {
            for(std::size_t z=0;z<2;++z) {
                auto& v=vertices[2*x+z];
                v.up=normalized(p+(east(p)*static_cast<double>(2*x)+north(p)*static_cast<double>(2*z))/world.config().radius);
                v.available=true;v.inland=true;v.level=10;v.spacing=2;
                v.altitude=x==0 ? 9.96 : x==3 ? 10.15 : 10.04;
            }
            if(x>0) {
                const auto a=2*(x-1);triangles.push_back({a,a+2,a+1});triangles.push_back({a+1,a+2,a+3});
            }
        }
        WaterSurfaceCache cache;
        const auto update=[&]{cache.invalidate();cache.update(world,water,vertices,triangles,p,east(p),-north(p));};
        update();
        const auto& points=cache.points();
        near(points[2].shoreDistance,1,1e-5,"Distance to the interpolated still-water line");
        near(points[8].shoreSill,.15,1e-9,"Hollow remembers the crest of the intervening ridge");
        require(points[8].shoreOpen>.99 && points.back().shoreOpen==0,"Shore has finite connected reach");
        require(std::find(cache.wetTriangles().begin(),cache.wetTriangles().end(),4)!=cache.wetTriangles().end(),"Fully dry triangle close to water remains drawable");
        for(std::size_t i:{6U,7U}) vertices[i].altitude=11;
        update();require(points[8].shoreOpen==0,"High barrier blocks the basin behind it");
        for(std::size_t i:{6U,7U}) {vertices[i].altitude=10.04;vertices[i].river=true;}
        update();require(points[8].shoreOpen==0,"A separate river ribbon cannot propagate lake waves");
        for(std::size_t i:{6U,7U}) {vertices[i].river=false;vertices[i].level=10.02;}
        update();require(points[8].shoreOpen==0,"A neighbouring lake at another level cannot carry the wave");
    });
    test("water_view","Wave clock advances and retreats across sand, rock, calm water and ice",[] {
        World world;const auto p=world.findCoast().position;Weather weather(world,p,79*86400);
        WaterMotion motion(world,p);motion.setWindExperiment(20);motion.synchronize(world,weather,p);
        require(motion.significantHeight()>.1,"Wind produces a measurable shore wave");
        double sandMin=10,sandMax=-10,rockMin=10,rockMax=-10;
        bool flooded=false,exposed=false,wetFilm=false;
        for(int frame=0;frame<100;++frame) {
            const auto waves=motion.shoreWaves();
            const auto front=[&](double slope) {
                double edge=-10;
                for(int i=-160;i<=160;++i) {
                    const double x=i*.05,depth=-x*slope;
                    const auto q=normalized(p+east(p)*(x/world.config().radius));
                    const auto w=waves.sample(q,depth,true,std::abs(x),1,2);
                    if(depth+w.rise*w.blend>0) edge=x;
                }
                return edge;
            };
            const auto sand=front(.08),rock=front(.8);
            sandMin=std::min(sandMin,sand);sandMax=std::max(sandMax,sand);
            rockMin=std::min(rockMin,rock);rockMax=std::max(rockMax,rock);
            const auto dry=waves.sample(p,-.04,true,1,1,2),wet=waves.sample(p,.04,true,1,1,2);
            flooded|=dry.rise*dry.blend>.04;exposed|=wet.rise*wet.blend<-.04;
            wetFilm|=dry.previousRise*dry.blend>.04 && dry.rise*dry.blend<.04;
            near(waves.sample(p,-.04,true,1,1,2).rise,dry.rise,0,"Paused shore is repeatable");
            const auto lake=waves.sample(p,-.04,false,1,1,2);
            require(std::abs(lake.rise)<=.18 && lake.foam<=.32,"Sheltered inland wash stays small");
            const auto sheltered=waves.sample(p,-.02,false,2,1,2,.17);
            if(lake.rise<.11) require(sheltered.rise<.02,"Low waves cannot appear in the hollow behind a ridge");
            for(const auto w:{waves.sample(p,0,true,1,0,2),waves.sample(p,0,true,ShoreWaves::reach,1,2),waves.sample(p,0,true,1,1,28)})
                require(w.rise==0 && w.foam==0 && w.blend==0,"Closed ice, out-of-range shore and coarse mesh are quiet");
            motion.advanceClock(.12);
        }
        require(flooded && exposed && wetFilm,"The crest covers dry sand and leaves a wet band as it retreats");
        require(sandMax-sandMin>1 && sandMax-sandMin>3*(rockMax-rockMin),"Gentle slope gives a wider horizontal excursion than a cliff");
        WaterMotion calm(world,p);calm.setWindExperiment(0);calm.synchronize(world,weather,p);
        require(calm.shoreWaves().sample(p,0,true,1,1,2).blend==0,"A flat spectrum leaves the shore still");
        world.modules().set(Module::WaterMotion,false);motion.synchronize(world,weather,p);
        require(motion.shoreWaves().sample(p,0,true,1,1,2).blend==0,"Disabling water motion removes swash");
    });
    test("water_view","Retreat film clips a narrow band crossing a triangle with no corner inside it",[] {
        const std::array<SwashTrailPoint,3> bed{{{{0,0,0},1,3},{{6,0,0},-5,-3},{{0,0,4},1,3}}};
        std::array<SwashTrailPoint,5> film{};
        const auto n=clipSwashTrail(bed,film);
        require(n==4,"Two shoreline crossings cut a four-corner strip");
        double area=0;
        for(std::size_t i=0;i<n;++i) {
            require(film[i].currentDepth<=1e-9 && film[i].previousDepth>=-1e-9,"Film is exposed ground covered by the last wave");
            require(film[i].bed.x>=1-1e-9 && film[i].bed.x<=3+1e-9,"Both waterlines meet the ground at the correct position");
            area+=cross(film[i].bed,film[(i+1)%n].bed).y;
        }
        near(std::abs(area)*.5,16./3.,1e-9,"Clipped wet area matches the sloping triangle");
        for(double depth:{-1.,1.}) {
            auto uniform=bed;for(auto& v:uniform) {v.currentDepth=depth;v.previousDepth=depth;}
            require(clipSwashTrail(uniform,film)==0,"No retreat film on uniformly dry or submerged ground");
        }
    });
    test("water_view","Hydrology steps invalidate depth without freezing waves or changing the world",[] {
        World world;Explorer explorer(world);const auto p=explorer.up();Simulation sim(world,p,79*86400);
        const double height=explorer.altitude();const std::array<SurfaceWaterVertex,3> vertices{{{p,{},world.elevation(p),true,false,2},{p,{},world.elevation(p),true,false,2},{p,{},world.elevation(p),true,false,2}}};
        const std::array<std::array<std::size_t,3>,1> triangles{{{0,1,2}}};WaterSurfaceCache cache;
        const auto update=[&]{return cache.update(world,sim.water,vertices,triangles,p,east(p),-north(p));};
        update();const auto budget=sim.water.budget();const auto clock=sim.motion.seconds();
        sim.motion.advanceClock(.4);require(!update() && sim.motion.seconds()>clock,"Wave clock advances without invalidating hydrostatic samples");
        near(sim.water.budget().storedWaterM3,budget.storedWaterM3,0,"Sampling does not consume water");near(explorer.altitude(),height,0,"Sampling does not change collision height");
        sim.setRainExperiment(120);sim.advance(world,p,120);require(update(),"Rain and erosion step refresh the cache");
        const auto ground=sim.water.sample(p);require(ground.depth>.0005 && !cache.wetTriangles().empty(),"New puddle becomes visible");
        near(cache.points()[0].depth,ground.depth*ground.weight,0,"Cache follows live runoff exactly");
        require(!update() && cache.rebuilds()==2,"Repeated frames do not repeat the hydrology query");
        sim.water.synchronize(world,normalized(p+east(p)*(400/world.config().radius)));require(update(),"Relocating the domain refreshes depth");
        world.modules().set(Module::Hydrology,false);sim.water.synchronize(world,p);require(update(),"Disabled hydrology invalidates held water");
        require(cache.wetTriangles().empty(),"No stale puddle after disabling hydrology");
    });
    test("water_view","Mesh replacement and world reload invalidate equal-size snapshots",[] {
        World world;const auto p=world.findLand();Hydrology water(world,p);WaterSurfaceCache cache;
        std::array<SurfaceWaterVertex,3> vertices{};for(auto& v:vertices) {v.up=p;v.available=true;v.inland=true;v.altitude=10;v.level=11;}
        const std::array<std::array<std::size_t,3>,1> triangles{{{0,1,2}}};
        const auto update=[&]{return cache.update(world,water,vertices,triangles,p,east(p),-north(p));};
        update();for(auto& v:vertices) v.altitude=12;
        cache.invalidate();require(update() && cache.wetTriangles().empty(),"Same vertex count with a new mesh is not a cache hit");
        cache.invalidate();require(update(),"Explicit world load refreshes equal counters");
        world.modules().set(Module::Ocean,false);require(update(),"Ocean state is part of the key");
        Config config;config.seed=119;World other(config);Hydrology otherWater(other,p);
        require(cache.update(other,otherWater,vertices,triangles,p,east(p),-north(p)),"New seed with matching counters cannot reuse old samples");
        const std::array<std::array<std::size_t,3>,1> invalid{{{0,1,9}}};cache.invalidate();bool rejected=false;
        try {cache.update(other,otherWater,vertices,invalid,p,east(p),-north(p));}catch(const std::invalid_argument&) {rejected=true;}
        require(rejected,"Invalid indices rejected before culling");
    });
}
