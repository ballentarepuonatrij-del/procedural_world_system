void registerForestTests() {
    test("forest","Competition follows nearby established crowns and crosses query boundaries",[] {
        World w;
        const auto center=normalized(Vec3{.429104932278,.256838049998,.865969498982});
        const auto radius=w.config().radius;
        const auto other=normalized(center+east(center)*(38/radius));
        std::map<std::uint64_t,SurfaceObject> catalogue;
        for(const auto& site:surfaceSites(w,center,135,false)) if(site.kind==DetailKind::Tree)
            require(catalogue.emplace(site.id,site).second,"Every forest root is unique");
        unsigned trees=0,saplings=0,stretched=0,avenues=0,overlap=0;
        for(const auto& site:surfaceSites(w,other,80)) if(site.kind==DetailKind::Tree) {
            const auto& original=catalogue.at(site.id);
            require(length(original.up-site.up)==0 && original.competition==site.competition && original.recruit==site.recruit,
                    "Crown shape and generation are independent of observer and ground-cover queries");
            const auto tree=grownObject(site);
            if(tree.height>=.3) ++trees;
            if(tree.height>=.3 && tree.height<5) ++saplings;
            if(site.recruit) {
                for(const auto& [id,neighbour]:catalogue) if(id!=site.id)
                    require(length(neighbour.up-site.up)*radius>=2.8-1e-6,"New recruits have distinct rooting space");
            }
            if(tree.plant.stage!=GrowthStage::Mature) continue;
            auto isolated=site;isolated.competition=0;
            const auto open=grownObject(isolated);
            if(tree.height>1.24*open.height && tree.radius<open.radius) ++stretched;
            unsigned closeCanopies=0;double closestCrown=1e6;
            for(const auto& [id,next]:catalogue) if(id!=site.id) {
                const double distance=length(site.up-next.up)*radius;
                const auto initial=plantState(next.species,id,0,next.suitability,false,next.recruit);
                const double height=next.height*initial.size;
                if(height>=15 && distance<7) ++closeCanopies;
                if(height>.7) closestCrown=std::min(closestCrown,distance);
            }
            if(closeCanopies>=2) require(site.competition>.50,"Close canopy trees compete for light");
            if(closestCrown>=14) require(site.competition==0,"A clearing has no competing canopy");
            if(site.competition<.45) ++avenues;
            ++overlap;
        }
        require(trees>120 && saplings>20 && stretched>30 && avenues>0 && overlap>35,
                "Dense stands contain both light-demanding crowns and open patches with small trees");
    });
    test("forest","A forest tour on another planet leaves room to walk",[] {
        Config config;config.seed=7349;World w(config);
        const auto route=findForest(w,Biome::Forest);
        const auto sites=surfaceObjects(w,route.position,50,false);
        require(std::ranges::count_if(sites,[](const auto& site){return site.recruit;})>8,"Another seed generates recruitment");
        const auto e=east(route.position),n=north(route.position);
        for(unsigned ray=0;ray<32;++ray) {
            const double bearing=tau*ray/32.;const auto axis=n*std::cos(bearing)+e*std::sin(bearing);
            const bool clear=std::ranges::none_of(sites,[&](const auto& o) {
                if(o.collisionRadius()==0) return false;
                const auto offset=(o.up-route.position)*config.radius;
                return length(offset-axis*clamp(dot(offset,axis),0.,10.))<o.collisionRadius()+.6;
            });
            if(!clear) continue;
            Explorer walker(w);walker.teleport(w,route.position);
            walker.look(std::remainder(bearing-walker.heading(),tau),0);
            for(int step=0;step<40;++step) walker.update(w,{1,0,0,false,false},.1);
            require(length(walker.up()-route.position)*config.radius>8,"Researcher walks a clear corridor between trees");
            return;
        }
        throw std::runtime_error("No walkable corridor at the forest stop");
    });
    test("forest","The same young tree can grow into the canopy",[] {
        World w;SurfaceObject site{};site.kind=DetailKind::Tree;site.species=Species::Pine;site.id=3104;
        const auto& traits=plantTraits(site.species);
        site.height=traits.height;site.radius=traits.height*traits.widthRatio;site.suitability=.9;
        site.competition=.85f;site.recruit=true;
        Flora flora;const auto start=grownObject(site,&flora);
        require(start.height>0 && start.height<5 && start.crownCompetition()<.01,"Young, leafy lower tier");
        flora.advanceDays(w,traits.maturityDays);
        const auto adult=grownObject(site,&flora);
        require(adult.plant.stage==GrowthStage::Mature && adult.height>28 && adult.crownCompetition()>.8,
                "Young cohort matures on the ordinary flora clock");
        auto open=site;open.competition=0;const auto isolated=grownObject(open,&flora);
        require(adult.height>isolated.height && adult.radius<isolated.radius &&
                adult.collisionRadius()/adult.height<isolated.collisionRadius()/isolated.height,
                "Growth under competition produces a slender stem and narrower crown");
        const auto firstLeaves=[](SurfaceObject tree) {
            tree.evergreen=true;double height=tree.height;
            for(const auto& face:detailMesh(tree,{},{0,1,0},{1,0,0},false))
                if(face.uv[0].cutout()) height=std::min(height,face.triangle.a.y);
            return height/tree.height;
        };
        require(firstLeaves(adult)>firstLeaves(isolated)+.15,"Crowded adults carry live branches higher on the trunk");
        require(treeModelRange(start)>=32 && treeModelRange(start)<treeModelRange(adult),
                "Nearby shoots retain branches and tall crowns retain models further out");
    });
}
