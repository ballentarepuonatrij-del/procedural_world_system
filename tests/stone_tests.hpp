// Fixed fieldstones in the reference seed let walking, jumping and saving
// exercise the regular world generator and navigation entry point.
SurfaceObject walkingStone(const World& world,std::uint64_t id) {
    const auto anchor=findFieldstone(world,StoneVisit::Pile).target;
    const auto rocks=surfaceObjects(world,anchor.up,105,false);
    const auto site=std::find_if(rocks.begin(),rocks.end(),[&](const auto& o){return o.id==id;});
    require(site!=rocks.end(),"Reference rock exists");return *site;
}
void faceStone(Explorer& e,Vec3 target) {
    const auto up=e.up(),to=normalized(target-up*dot(target,up));
    e.look(std::remainder(std::atan2(dot(to,east(up)),dot(to,north(up)))-e.heading(),tau),0);
}
void approachStone(Explorer& e,const World& w,const SurfaceObject& stone) {
    e.teleport(w,normalized(stone.up+east(stone.up)*((stone.radius+1.25)/w.config().radius)));
    faceStone(e,stone.up);
}
void registerStoneTests() {
    test("rocks","The same embedded pile is found from every member and across query boundaries",[] {
        for(auto seed:{42U,701U}) {
            Config config;config.seed=seed;World world(config);
            const auto view=findFieldstone(world,StoneVisit::Pile);const auto& anchor=view.target;
            const auto sites=surfaceSites(world,anchor.up,stonePileReach+1,false);
            std::set<std::uint64_t> ids;unsigned touching=0;
            for(const auto& stone:sites) if(stone.kind==DetailKind::Rock && stone.stoneGroup==anchor.id) {
                require(ids.insert(stone.id).second,"Every member has a distinct identity");
                const auto exact=surfaceSites(world,stone.up,.16,false);
                const auto it=std::find_if(exact.begin(),exact.end(),[&](const auto& other){return other.id==stone.id;});
                require(it!=exact.end() && it->stoneGroup==anchor.id && it->moss==stone.moss && it->lithology==stone.lithology,"A tiny query rediscovers the original member");
                near(stone.elevation,world.elevation(stone.up),1e-8,"Rooted at its own ground height");
                require(stone.lithology==world.geology(stone.up).rockAt(stone.elevation).rock,"Local bedrock species");
                require(!world.climatology(stone.up).ocean && !world.waterNetwork()->sample(stone.up).wet,"Dry substrate");
                require(stone.collisionRadius()>0 && stone.collisionHeight()==stone.height,"Each block has a collision obstacle");
                if(stone.id==anchor.id) continue;
                const double distance=length(stone.up-anchor.up)*config.radius;
                require(distance<stonePileReach && distance>.16,"Satellite within the generation halo");
                touching+=distance<.90*(stone.radius+anchor.radius);
            }
            require(touching>=2 && ids.size()>=4,"Large blocks have contacting shoulders");
            world.modules().set(Module::Biomes,false);
            const auto bare=surfaceSites(world,anchor.up,stonePileReach+1,false);
            for(const auto& o:bare) if(o.stoneGroup==anchor.id) {
                const auto tiny=surfaceSites(world,o.up,.16,false);
                require(std::any_of(tiny.begin(),tiny.end(),[&](const auto& s){return s.id==o.id && s.moss==0;}),"Generation halo also works without vegetation");
            }
        }
    });
    test("rocks","Step onto a low fieldstone, settle and walk off at different frame rates",[] {
        World w;const auto s=walkingStone(w,7570492264319656998ULL);
        const auto radius=w.config().radius;
        for(double dt:{1./30,1./120}) {
            Explorer e(w);approachStone(e,w,s);
            double view=e.altitude(),largestRise=0;
            for(int frame=0;frame<2/dt && length(e.up()-s.up)*radius>.06;++frame) {
                e.update(w,{1},dt);
                const double eye=e.altitude()+e.stepViewOffset();
                largestRise=std::max(largestRise,eye-view);view=eye;
                require(e.grounded(),"The low shoulder is walked up without jumping");
            }
            require(length(e.up()-s.up)*radius<.065,"Walk reaches the crown");
            near(e.altitude()-Explorer::eyeHeight-w.elevation(e.up()),.314,.025,"The small stone supports the whole body");
            require(largestRise<4.2*dt,"The eyes ease through the step");
            const double height=e.altitude();e.update(w,{},1);
            near(e.altitude(),height,1e-8,"Resting on the crown");near(e.stepViewOffset(),0,.0001,"Eyes settle at standing height");
            e.update(w,{1},.9);
            require(length(e.up()-s.up)*radius>1.5 && e.grounded(),"Walker crosses the far edge");
            near(e.altitude()-Explorer::eyeHeight,w.elevation(e.up()),.001,"Back on the terrain");
        }
    });
    test("rocks","Jump from the ground onto a metre-high boulder and resume on its crown",[] {
        World w;const auto s=walkingStone(w,8031484956511550960ULL);const double r=w.config().radius;
        Explorer e(w);approachStone(e,w,s);Simulation sim(w,e.up(),79*86400.);
        auto& water=sim.water;
        e.update(w,{1},.95,&water);
        require(length(e.up()-s.up)*r>.90,"The steep face stops an ordinary step");
        near(e.altitude()-Explorer::eyeHeight,water.ground(w,e.up()),.035,"No upward snap against the side");
        bool airborne=false,landed=false;
        for(int i=0;i<150;++i) {
            const bool moving=length(e.up()-s.up)*r>.04;
            if(moving) faceStone(e,s.up);
            e.update(w,{moving ? 1. : 0.,0,0,false,i<7},1./120,&water);
            airborne|=!e.grounded();
            if(airborne && !landed && e.grounded()) {
                require(e.altitude()-Explorer::eyeHeight-water.ground(w,e.up())>.84,"First landing is on the rock");
                landed=true;
            }
        }
        require(landed && length(e.up()-s.up)*r<.08,"The jump reaches the upper face");
        near(e.altitude()-Explorer::eyeHeight-water.ground(w,e.up()),1.02,.04,"Standing height above the ground");
        const auto h=e.altitude();
        auto saved=decodeState(encodeState(w,e,sim,SessionState{},17));
        saved->explorer.update(saved->world,{},.6,&saved->simulation.water);
        near(saved->explorer.altitude(),h,1e-6,"A restored walker still stands on the same facet");
        w.modules().set(Module::SurfaceDetail,false);e.update(w,{},.1,&water);
        require(!e.grounded() && e.altitude()<h,"Removing the support starts a fall");
        e.update(w,{},1,&water);near(e.altitude()-Explorer::eyeHeight,water.ground(w,e.up()),1e-5,"Landing on the uncovered ground");
        w.modules().set(Module::SurfaceDetail,true);e.update(w,{},.01,&water);
        near(e.altitude(),h,1e-6,"Restoring detail at the observer recovers the solid surface");
    });
    test("rocks","A high ledge stops a jump and a pile carries the walker across adjacent blocks",[] {
        World w;const auto anchor=findFieldstone(w,StoneVisit::Pile).target;const double r=w.config().radius;
        Explorer e(w);approachStone(e,w,anchor);Hydrology water(w,e.up());
        e.update(w,{1},.9,&water);
        double peak=0;
        for(int i=0;i<120;++i) {
            e.update(w,{1,0,0,false,i<9},1./120,&water);
            peak=std::max(peak,e.altitude()-Explorer::eyeHeight-water.ground(w,e.up()));
        }
        require(peak>.90 && peak<1.12 && length(e.up()-anchor.up)*r>1.3,"A jump into the high side has its ordinary ballistic apex");
        e.teleport(w,anchor.up,&water);e.flying=true;e.flightSpeed=8;
        e.update(w,{0,0,1},.8,&water);e.flying=false;e.update(w,{},1.7,&water);
        near(e.altitude()-Explorer::eyeHeight-water.ground(w,e.up()),2.39,.06,"Landing from above on the tallest block");
        const auto neighbour=walkingStone(w,16095764420814861519ULL);
        for(int i=0;i<155 && length(e.up()-neighbour.up)*r>.04;++i) {
            faceStone(e,neighbour.up);e.update(w,{1},1./120,&water);
            require(e.grounded() && e.altitude()-Explorer::eyeHeight-water.ground(w,e.up())>.77,"Shared shoulders stay above the soil");
        }
        require(length(e.up()-neighbour.up)*r<.05,"The lower boulder is reachable across the pile");
        e.update(w,{},.5,&water);
        near(e.altitude()-Explorer::eyeHeight-water.ground(w,e.up()),1.16,.045,"Standing on the neighbour");
    });
    test("rocks","Foot contacts match visible sloped rock triangles across a terrain rebase",[] {
        World w;const auto s=findFieldstone(w,StoneVisit::Pile).target;const double r=w.config().radius;
        Explorer e(w);Hydrology water(w,s.up);e.teleport(w,s.up,&water);e.update(w,{},.05,&water);
        for(double offset:{0.,9.}) {
            const auto view=normalized(s.up+east(s.up)*(offset/r));
            const auto mesh=makeTerrainMesh(w,water,view,e.altitude(),79*86400.);
            const auto origin=mesh.anchor*r;
            std::vector<PlantSite> sites;
            for(const auto& site:mesh.plants) if(site.object.kind==DetailKind::Rock && length(site.object.up-s.up)*r<9) sites.push_back(site);
            const auto visible=makePlantMesh(sites,mesh.anchor,mesh.east,mesh.north,r,Flora{});
            FootingSurface solid;
            for(std::size_t i=0;i<visible.stones.size();i+=3) {
                const auto a=visible.stones[i].position,b=visible.stones[i+1].position,c=visible.stones[i+2].position;
                if(cross(b-a,c-a).y>0) solid.add(a,b,c);
            }
            const BodySurface visibleFloor=[&](Vec3 p) {
                const auto delta=p-origin;
                const Vec3 local{dot(delta,mesh.east),1e5,dot(delta,mesh.north)};
                const auto top=solid.height(local);require(top.has_value(),"Visible triangle under the planted boot");
                return BodyContact{origin+mesh.east*local.x+mesh.anchor*(*top)+mesh.north*local.z};
            };
            const BodySurface physics=[&](Vec3 p) {
                const auto up=normalized(p);auto h=e.objectSupport(up,e.altitude()-Explorer::eyeHeight+.40);
                require(h.has_value(),"The nearby shell supports the foot");return BodyContact{up*(r+*h)};
            };
            const auto feet=e.up()*(r+e.altitude()-Explorer::eyeHeight);
            for(double x:{-.45,-.17,.23,.49}) for(double z:{-.55,-.19,.25,.72}) {
                const auto p=feet+east(s.up)*x+north(s.up)*z;
                near(dot(physics(p).support-visibleFloor(p).support,s.up),0,.0002,"Visible and load-bearing heights agree away from the crown");
                const auto eye=p+mesh.anchor*5-origin;
                SurfaceRay pick({dot(eye,mesh.east),dot(eye,mesh.anchor),dot(eye,mesh.north)},{0,-1,0},.08);
                mesh.picks.query(pick);visible.picks.query(pick);
                require(pick.closest() && pick.closest()->kind==SurfaceKind::Stone,"Rock occludes the ground");
                const auto hit=pick.closest()->transformed(origin,mesh.east,mesh.anchor,mesh.north);
                near(length(hit.point-visibleFloor(p).support),0,1e-7,"Planet coordinates survive scene rebasing");
                near(length(hit.normal),1.,1e-9,"Unit planet-space normal");
            }
            ExplorerGait gait;const auto pose=gait.update({e.up()*(r+e.altitude()),e.up(),e.horizontalForward()},.05,physics);
            for(const auto& boot:pose.boots) {
                require(boot.planted,"Both boots plant on the upper surface");
                near(soleClearance(pose,boot,visibleFloor),0,.0002,"The sole touches the visible boulder");
            }
        }
    });
    test("rocks","Moss is patchy in moist habitat and absent from deserts, open water and permanent ice",[] {
        Sample h;h.biome=Biome::Forest;h.temperature=286;h.precipitation=1350;
        require(mossSuitability(h)>.90,"Humid forest supports moss");
        for(auto biome:{Biome::Desert,Biome::Ice,Biome::Beach}) {h.biome=biome;near(mossSuitability(h),0,0,"Unsuitable biome");}
        h.biome=Biome::Forest;h.ocean=true;near(mossSuitability(h),0,0,"No marine caps");
        h.ocean=false;h.temperature=std::numeric_limits<double>::quiet_NaN();near(mossSuitability(h),0,0,"No moss in vacuum");
        World w;const auto moss=findFieldstone(w,StoneVisit::Moss),dry=findFieldstone(w,StoneVisit::Dry);
        require(moss.target.moss>.60f && !moss.target.stoneGroup && !dry.target.stoneGroup && dry.target.moss==0,"Solitary stones in wet and dry climates");
        unsigned clean=0,green=0;
        for(const auto& s:surfaceSites(w,moss.target.up,220,false)) if(s.kind==DetailKind::Rock) {if(s.moss>0) ++green;else ++clean;}
        require(clean>0 && green>0,"Individual stones in the same habitat differ");
        const auto repeated=findFieldstone(w,StoneVisit::Moss);
        require(repeated.target.id==moss.target.id && length(repeated.position-moss.position)<1e-12,"Same seed and habitat lead back to the same stone");
    });
    test("rocks","Closed nested stone shells straddle the soil and keep material, snow and shadows registered",[] {
        for(auto kind:{Rock::Granite,Rock::Shale,Rock::Basalt,Rock::Limestone}) {
            SurfaceObject stone;stone.id=31;stone.kind=DetailKind::Rock;stone.lithology=kind;
            stone.height=1.75;stone.radius=2.;stone.angle=.74;stone.moss=.86f;
            stone.stoneGroup=stone.id;stone.up=normalized(Vec3{.8,.4,-.3});
            std::vector<StoneVertex> nearShell;std::vector<Triangle> shadow;
            appendStoneMesh(stone,{}, {0,1,0},{1,0,0},StoneLod::Near,.24,nearShell,&shadow);
            std::vector<StoneVertex> middle,far;
            appendStoneMesh(stone,{}, {0,1,0},{1,0,0},StoneLod::Middle,.24,middle);
            appendStoneMesh(stone,{}, {0,1,0},{1,0,0},StoneLod::Far,.24,far);
            require(nearShell.size()==1536 && middle.size()==384 && far.size()==96 && shadow.size()==512,"Bounded visual and stencil detail");
            using Point=std::array<double,3>;
            const auto key=[](Vec3 v)->Point{return {v.x,v.y,v.z};};
            std::set<Point> points;std::map<std::pair<Point,Point>,std::array<int,2>> edges;
            double low=0,high=0;unsigned moss=0,exposed=0,snow=0;
            for(std::size_t i=0;i<nearShell.size();i+=3) {
                const auto& a=nearShell[i];const auto b=nearShell[i+1].position,c=nearShell[i+2].position;
                const auto normal=normalized(cross(b-a.position,c-a.position));
                require(length(cross(b-a.position,c-a.position))>1e-7 && dot(normal,a.normal)>.55,"Finite outward face shading");
                for(unsigned j=0;j<3;++j) {
                    const auto& v=nearShell[i+j];const auto start=key(v.position),end=key(nearShell[i+(j+1)%3].position);
                    auto& edge=edges[std::minmax(start,end)];++edge[start<end ? 0 : 1];points.insert(start);
                    low=std::min(low,v.position.y);high=std::max(high,v.position.y);
                    if(v.position.y<-.45) require(v.moss<.25f,"Bare underground face");
                    moss+=v.moss>.65f;exposed+=v.position.y>.1 && v.moss<.19f;snow+=v.snow>.95f;
                    if(v.normal.y<=0) near(v.snow,0,0,"No snow on underside");
                }
            }
            std::vector<StoneVertex> slope;
            appendStoneMesh(stone,{}, {0,1,0},{1,0,0},StoneLod::Far,0,slope,nullptr,normalized(Vec3{-.6,1,0}));
            for(std::size_t i=0;i<far.size();++i) {
                const double settle=kind==Rock::Shale ? .72 : .49;
                near(slope[i].position.y-far[i].position.y,settle*.60*far[i].position.x,1e-10,"The foundation follows the rendered bank");
            }
            for(const auto& edge:edges) require(edge.second==std::array{1,1},"Each edge has exactly two opposite incident faces");
            for(const auto& v:far) require(points.contains(key(v.position)),"Far outline uses the near shell");
            for(std::size_t i=0;i<shadow.size();++i) require(length(shadow[i].a-nearShell[i*3].position)==0,"Near shadow cap follows visible fractures");
            require(-low/(high-low)>.25 && -low/(high-low)<.61 && high>stone.height*.80,"Partially embedded at realistic depth");
            require(moss>0 && exposed>0 && snow>0,"Upper caps share a surface with visible bare patches and seasonal snow");
        }
    });
}
