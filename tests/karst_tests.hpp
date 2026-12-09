void walkKarstRoute(Explorer& e,const World& w,const CaveSite& site,std::size_t route,bool reverse,const Hydrology* water=nullptr) {
    const auto& k=*site.karst;const auto& r=k.routes.at(route);
    for(std::size_t j=0;j<r.count;++j) {
        const auto& p=k.passages[r.first+(reverse ? r.count-1-j : j)];
        const auto goal=reverse ? p.a : p.b;walkTo(e,w,site.directionAt(goal.x,goal.z),water);
    }
}
void registerKarstTests() {
    test("karst","Open-air flight keeps the selected speed over karst",[] {
        Config config;config.seed=6996;World w(config);
        const auto start=direction(radians(7.765604735182),radians(-70.29537375162));
        const auto cave=w.caveSite(start);
        require(cave && !cave->passage(start).valid(),"Reported position is near a cave, outside its passages");
        for(const bool boost:{false,true}) for(const int fps:{30,60}) {
            Explorer e(w);e.teleport(w,start);e.flying=true;e.flightSpeed=20000;
            const double altitude=1687.581368247;
            e.update(w,{0,0,1,false,false},(altitude-e.altitude())/e.flightSpeed);
            near(e.altitude(),altitude,1e-7,"Climb freely above the site");
            e.look(radians(89.19255584516),0);
            for(int i=0;i<fps;++i) e.update(w,{1,0,0,boost,false},1./fps);
            const double arc=std::atan2(length(cross(start,e.up())),dot(start,e.up()));
            near(arc*(config.radius+altitude),e.flightSpeed*(boost ? 8 : 1),.01,"Selected distance in one second of flight");
        }
    });
    test("karst","Fast flight crosses a shaft lip and stays above closed roofs",[] {
        World w;const auto place=w.findLandmark(Landform::Karst,w.findLand());
        const auto site=w.caveSite(place.position).value();
        const auto shaft=site.karst->shaft;
        const auto opening=site.directionAt(shaft.x,shaft.z);
        Explorer e(w);e.teleport(w,opening);e.flying=true;e.flightSpeed=20000;
        const double lip=w.elevation(opening)+Explorer::eyeHeight;
        const double tick=1./120;
        e.update(w,{0,0,1,false,false},10./e.flightSpeed);
        near(e.altitude(),lip+10,1e-6,"Full ascent speed directly above an opening");
        e.update(w,{0,0,-1,false,false},tick);
        near(e.altitude(),lip-30*(tick-10./e.flightSpeed),1e-6,"Descent slows where the boots cross the lip");
        const double inside=e.altitude();
        e.update(w,{0,0,-1,true,false},.1);
        near(e.altitude(),inside-3,1e-6,"Boost also respects passage clearance in an unroofed shaft");
        auto sideways=e;
        sideways.update(w,{0,0,-1,false,false},.5);
        sideways.update(w,{1,0,0,true,false},1);
        require(length(sideways.up()-opening)*site.radius<15 && sideways.altitude()<lip-14,
                "The shaft wall stops lateral flight below the rim");
        e.flightSpeed=12;e.update(w,{0,0,1,false,false},.1);
        near(e.altitude(),inside-1.8,1e-6,"A slower selected speed still works in the shaft");
        e.flightSpeed=20000;e.update(w,{0,0,1,false,false},.15);
        require(e.altitude()>lip+100,"Selected speed resumes on clearing the lip");

        const auto gallery=site.nodes[4];
        const auto roof=site.directionAt(gallery.x,gallery.z);
        const double top=w.elevation(roof)+Explorer::eyeHeight;
        require(site.passage(roof).ceiling<top-25,"Covered gallery has solid overburden");
        e.teleport(w,roof);e.update(w,{0,0,1,false,false},.01);
        near(e.altitude(),top+200,1e-6,"Full flight speed over a covered gallery");
        e.update(w,{0,0,-1,true,false},.1);
        near(e.altitude(),top,1e-6,"Fast descent stops on the roof's outer surface");
        require(!e.underground(),"Surface observer stays outside the gallery");
        const auto approach=site.directionAt(0,-50);
        e.teleport(w,approach);
        require(e.altitude()<top-5,"Approach uphill from below the roof elevation");
        const double bearing=std::atan2(dot(roof,east(approach)),dot(roof,north(approach)));
        e.look(bearing,0);
        const double angle=std::atan2(length(cross(approach,roof)),dot(approach,roof));
        const double duration=angle*(site.radius+e.altitude())/(8*e.flightSpeed);
        require(duration<tick,"The boosted step spans the entrance and reaches the roof");
        e.update(w,{1,0,0,true,false},duration);
        near(length(e.up()-roof)*site.radius,0,.001,"Fast exterior flight reaches the hillside");
        near(e.altitude(),top,.001,"An uphill flight cannot enter a covered gallery through the rock");
    });
    test("karst","Seeded junctions, relief and drip points regenerate with the same clear routes",[] {
        std::set<std::size_t> topologies;
        for(std::uint64_t id=1;id<=32;++id) {
            const auto create=[&] {return makeCave({id,direction(.23,.89),true},6371000,220);};
            const auto site=create(),repeat=create();const auto& k=*site.karst;
            topologies.insert(k.routes.size());
            require(k.calcite.size()>50 && k.calcite.size()==repeat.karst->calcite.size(),"Drips cluster through the galleries");
            require(k.passages.size()==repeat.karst->passages.size(),"Seed fixes passage topology");
            bool hiddenBend=false;
            for(const auto& route:k.routes) {
                double arc=0,maxOffset=0;bool chordHitsRock=false;
                const double dx=route.end.x-route.start.x,dz=route.end.z-route.start.z,span=std::hypot(dx,dz);
                for(std::size_t j=0;j<route.count;++j) {
                    const auto& p=k.passages[route.first+j];
                    arc+=std::hypot(p.dx,p.dz);
                    maxOffset=std::max(maxOffset,std::abs((p.a.x-route.start.x)*dz-(p.a.z-route.start.z)*dx)/span);
                    const double t=static_cast<double>(j)/static_cast<double>(route.count);
                    const auto chord=site.columnLocal(route.start.x+dx*t,route.start.z+dz*t);
                    chordHitsRock=chordHitsRock || !chord.valid();
                }
                hiddenBend=hiddenBend || (arc>1.18*span && maxOffset>9 && chordHitsRock);
            }
            require(hiddenBend,"A winding passage bends behind solid rock");
            for(const auto& route:k.passages) for(int j=0;j<=12;++j) {
                const double t=j/12.,x=mix(route.a.x,route.b.x,t),z=mix(route.a.z,route.b.z,t);
                const auto c=site.passage(site.directionAt(x,z));
                require(c.valid() && c.ceiling-c.floor>Explorer::eyeHeight+.6,"Body fits throughout each connecting passage");
            }
            const auto shaft=site.columnLocal(k.shaft.x,k.shaft.z),sink=site.columnLocal(k.doline.x,k.doline.z);
            const double pitHeight=site.base+k.surface(k.shaft.x,k.shaft.z),sinkHeight=site.base+k.surface(k.doline.x,k.doline.z);
            require(shaft.floor+40<pitHeight && shaft.ceiling>pitHeight && sink.floor<sinkHeight && sink.ceiling>sinkHeight,"Two distinct open secondary entrances");
            const auto line=shaftRope(site);
            for(double travel=.25;travel<line.length();travel+=.5) {
                const auto boots=line.at(travel);
                if(boots.y>=site.base+k.surface(boots.x,boots.z)-.05) continue;
                const auto space=site.passage(site.directionAt(boots.x,boots.z));
                require(space.valid() && space.floor<=boots.y+.06 && space.ceiling>boots.y+Explorer::eyeHeight,
                        "The shaft line stays clear of rock from rim to floor");
            }
            const auto deep=site.nodes[8];require(sink.floor-site.columnLocal(deep.x,deep.z).floor>19,"Doline ramp gains elevation");
            for(std::size_t i=0;i<k.calcite.size();++i) {
                const auto& d=k.calcite[i];const auto& other=repeat.karst->calcite[i];
                near(other.x,d.x,0,"Repeated drip point");near(other.lower,d.lower,0,"Repeated growth");
                const auto clearance=site.passage(site.directionAt(d.x,d.z));
                near(clearance.ceiling,d.ceiling-d.upper,1e-6,"Hanging calcite limits head clearance");
                near(clearance.floor,d.floor+d.lower,1e-6,"Rising calcite supports or obstructs the feet");
            }
        }
        require(topologies.size()==3,"Networks differ in the number of loops");
    });
    test("karst","Walk into a doline, follow its sloping passage and return outside",[] {
        World w;w.modules().set(Module::SurfaceDetail,false);
        const auto place=w.findLandmark(Landform::Karst,w.findLand());const auto site=w.caveSite(place.position).value();
        const auto& k=*site.karst;const auto& mouth=k.doline;
        Explorer e(w);const auto outside=site.directionAt(mouth.x-19,mouth.z+6);
        Hydrology water(w,outside);e.teleport(w,outside,&water);
        walkTo(e,w,site.directionAt(mouth.x,mouth.z),&water);
        for(auto route:{10U,9U}) walkKarstRoute(e,w,site,route,true,&water);
        walkKarstRoute(e,w,site,8,false,&water);require(e.underground(),"Deep chamber has a closed roof");
        walkKarstRoute(e,w,site,8,true,&water);
        for(auto route:{9U,10U}) walkKarstRoute(e,w,site,route,false,&water);
        walkTo(e,w,outside,&water);require(!e.underground() && e.grounded(),"Walk back into daylight");
    });
    test("karst","Shaft opens in the terrain mesh and the line connects both levels",[] {
        World w;w.modules().set(Module::SurfaceDetail,false);
        const auto place=w.findLandmark(Landform::Karst,w.findLand());const auto site=w.caveSite(place.position).value();
        const auto rope=shaftRope(site);
        const Vec3 lip=rope.points.front(),foot=rope.points.back();
        const auto start=site.directionAt(lip.x,lip.z),bottom=site.directionAt(foot.x,foot.z);
        Explorer e(w);SessionState session;Simulation sim(w,start,session.seconds);
        e.teleport(w,start,&sim.water);require(e.toggleCaveRope(w),"Attach from dry rim");
        e.update(w,{0,0,-1,false,false},7,&sim.water);
        const double half=e.altitude();e.update(w,{},2,&sim.water);near(e.altitude(),half,0,"Hold height without input");
        auto copy=decodeState(encodeState(w,e,sim,session,38));require(copy->explorer.onCaveRope(),"Reload an attached explorer");
        for(int i=0;i<4;++i) copy->explorer.update(copy->world,{0,0,-1,false,false},5,&copy->simulation.water);
        auto& mover=copy->explorer;require(!mover.onCaveRope() && mover.grounded(),"Step onto the shaft floor");
        near(length(mover.up()-bottom)*site.radius,0,.01,"Lower end meets navigable bottom");
        walkKarstRoute(mover,w,site,11,true,&sim.water);require(mover.underground(),"Bottom spur connects to the gallery");
        walkKarstRoute(mover,w,site,11,false,&sim.water);walkTo(mover,w,bottom,&sim.water);require(mover.toggleCaveRope(w),"Reattach from the floor");
        for(int i=0;i<4;++i) mover.update(w,{0,0,1,true,true},5,&sim.water);
        require(!mover.onCaveRope() && !mover.underground(),"Climb out onto the dry rim");
        near(length(mover.up()-start)*site.radius,0,.01,"Ascent reaches original bank");
        const auto mesh=makeTerrainMesh(w,sim.water,bottom,foot.y+Explorer::eyeHeight,session.seconds);
        const auto underHole=mesh.footing.height({0,lip.y,0});
        require(underHole && std::abs(*underHole-foot.y)<1.2,"Rendered hole exposes the actual shaft floor");
        require(!mesh.caves.empty(),"Rock and calcite included in the terrain snapshot");
    });
}
