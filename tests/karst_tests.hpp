void walkKarstRoute(Explorer& e,const World& w,const CaveSite& site,std::size_t route,bool reverse,const Hydrology* water=nullptr) {
    const auto& k=*site.karst;const auto& r=k.routes.at(route);
    for(std::size_t j=0;j<r.count;++j) {
        const auto& p=k.passages[r.first+(reverse ? r.count-1-j : j)];
        const auto goal=reverse ? p.a : p.b;walkTo(e,w,site.directionAt(goal.x,goal.z),water);
    }
}
void registerKarstTests() {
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
