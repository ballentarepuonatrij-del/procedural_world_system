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
    test("rocks","A walker encounters an outer block of a generated pile",[] {
        World w;const auto anchor=findFieldstone(w,StoneVisit::Pile).target;const double radius=w.config().radius;
        const auto stones=surfaceObjects(w,anchor.up,stonePileReach,false);
        const SurfaceObject* target=nullptr;
        for(const auto& s:stones) if(s.stoneGroup==anchor.id && s.height>.4 && s.id!=anchor.id &&
            (!target || length(s.up-anchor.up)>length(target->up-anchor.up))) target=&s;
        require(target!=nullptr,"Pile has an outer boulder");
        const auto outward=normalized(target->up-anchor.up*dot(anchor.up,target->up));
        const auto start=normalized(target->up+outward*((target->collisionRadius()+1.30)/radius));
        Explorer e(w);e.teleport(w,start);
        e.look(std::atan2(dot(-outward,east(start)),dot(-outward,north(start))),0);
        e.update(w,{1,0,0,false,false},1.);
        const double range=length(e.up()-target->up)*radius;
        require(range>=target->collisionRadius()+.299 && range<target->collisionRadius()+.34,"An individual satellite stops the walker at its surface");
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
