void registerDistantTests() {
    test("distant","Terrain bands share edges, face outward and fit their draw bounds",[] {
        World w;const auto p=w.findLandmark(Landform::MountainValley,w.findLand()).position;
        Hydrology water(w,p);const auto mesh=makeTerrainMesh(w,water,p,w.surface(p)+2,79*86400);
        require(mesh.horizonTriangles>10000 && mesh.horizonTriangles<75000,"Bounded horizon mesh");
        const auto first=mesh.terrain.size()-mesh.horizonTriangles*3;
        double farthest=0;std::size_t middle=0;
        for(std::size_t i=first;i<mesh.terrain.size();i+=3) {
            const auto a=mesh.terrain[i].position,b=mesh.terrain[i+1].position,c=mesh.terrain[i+2].position;
            const auto radial=Vec3{a.x,a.y+w.config().radius,a.z};const auto n=cross(b-a,c-a);
            require(dot(radial,n)>0 && dot(mesh.terrain[i].normal,radial)>0,"Positive area and outward normals at every ring");
            const double d=std::hypot(a.x,a.z);farthest=std::max(farthest,d);
            if(d>6000 && d<18000) {
                const auto span=[](Vec3 v){return std::hypot(v.x,v.z);};
                require(std::max({span(a-b),span(b-c),span(c-a)})<.23*d,"Ridge sampling remains local in both axes");++middle;
            }
        }
        require(middle>1000 && farthest>150000,"Kilometre-scale relief and outer horizon both present");
        std::map<std::pair<std::size_t,std::size_t>,unsigned> edges;
        for(const auto& t:mesh.waterTriangles) for(unsigned i=0;i<3;++i) ++edges[std::minmax(t[i],t[(i+1)%3])];
        for(const auto& [edge,count]:edges) {
            const auto& a=mesh.waterVertices[edge.first].position;
            require(count==2 || (count==1 && std::hypot(a.x,a.z)>100000),"Only the exterior boundary is open");
        }
        std::vector<bool> seen(mesh.terrain.size()/3);
        for(const auto& batch:mesh.batches) {
            require(batch.count>0 && batch.count<=1024,"Upload work per terrain list is bounded");
            for(std::size_t i=batch.first;i<batch.first+batch.count;++i) {
                const auto v=mesh.drawOrder.at(i);require(!seen.at(v/3),"Unique triangle in draw batches");seen[v/3]=true;
                for(unsigned j=0;j<3;++j) require(length(mesh.terrain.at(v+j).position-batch.center)<=batch.radius+1e-7,"Bounds conservatively include all vertices");
            }
        }
        require(std::ranges::all_of(seen,[](bool included){return included;}),"Every triangle can be rendered");
    });
    test("distant","Individual distant trees use the same forest roots and cached habitats",[] {
        World w;const auto p=findForest(w,Biome::TemperateRainforest).position;
        const auto offset=normalized(p+east(p)*(190/w.config().radius));
        DistantTreeCatalogue catalogue(w,p),rebuilt(w,offset);
        require(catalogue.covers(w,offset),"Ordinary movement reuses the catalogue");
        const auto cached=catalogue.visible(offset,false),fresh=rebuilt.visible(offset,false);
        std::map<std::pair<std::uint64_t,int>,float> weights;
        std::map<std::uint64_t,SurfaceObject> close;
        for(const auto& site:cached) {
            require(site.weight>0 && site.weight<=1,"Valid coverage");
            weights[{site.tree.id,site.stride}]=site.weight;
            if(length(site.tree.up-offset)*w.config().radius<=420) close.emplace(site.tree.id,site.tree);
        }
        require(std::ranges::any_of(cached,[&](const auto& site) {
            return site.woodland && site.stride>1 && length(site.tree.up-offset)*w.config().radius<550;
        }),"Dense forest hands its first distant crowns over to stands");
        require(cached.size()==fresh.size() && weights.size()==fresh.size(),"Cached and fresh queries contain identical representatives");
        for(const auto& site:fresh) near(site.weight,weights.at({site.tree.id,site.stride}),0,"Blends follow the current observer");
        std::size_t matches=0;
        for(const auto& tree:surfaceSites(w,offset,420,false)) if(tree.kind==DetailKind::Tree) {
            const auto& proxy=close.at(tree.id);near(length(proxy.up-tree.up),0,0,"Same root");
            require(proxy.species==tree.species && proxy.height==tree.height && proxy.competition==tree.competition &&
                    proxy.recruit==tree.recruit,"Same species, canopy competition and growth history");++matches;
        }
        require(matches==close.size() && matches>25,"Exact near-model handover");
        for(const auto& site:catalogue.visible(offset,true)) require(length(site.tree.up-offset)*w.config().radius>420,"Near renderer owns its roots");
        Hydrology water(w,p);
        const auto mesh=makeTerrainMesh(w,water,p,w.surface(p)+130,79*86400);
        require(mesh.treeCards.size()>400 && std::ranges::any_of(mesh.treeCards,[](const auto& card) {
            return card.tile>=8 && std::hypot(card.base.x,card.base.z)>6500;
        }),"Distant woodland reaches the outer tier");
        for(std::size_t k=0;k<mesh.treeCards.size();k+=std::max<std::size_t>(1,mesh.treeCards.size()/24)) {
            const auto root=mesh.treeCards[k].base;bool seated=false;
            for(std::size_t j=0;j<mesh.terrain.size() && !seated;j+=3) {
                const auto a=mesh.terrain[j].position,b=mesh.terrain[j+1].position-a,c=mesh.terrain[j+2].position-a,d=root-a;
                const double det=b.x*c.z-b.z*c.x;if(std::abs(det)<1e-9) continue;
                const double u=(d.x*c.z-d.z*c.x)/det,v=(b.x*d.z-b.z*d.x)/det;
                seated=u>=-1e-8 && v>=-1e-8 && u+v<=1.00000001 && std::abs(d.y-u*b.y-v*c.y)<1e-5;
            }
            require(seated,"Billboard root touches the rendered terrain triangle");
        }
        w.modules().set(Module::Biomes,false);
        require(!catalogue.covers(w,p) && DistantTreeCatalogue(w,p).visible(p,false).empty(),"Disabling habitats removes the distant population");
    });
    test("distant","Cloud coverage is radial, seeded, bounded and responds to weather switches",[] {
        World w;const auto p=normalized(Vec3{1,1,1});Simulation sim(w,p,79*86400);
        near(localCloudWeight(6000),1,0,"Detailed interior");
        near(localCloudWeight(11000),0,0,"Gone before the square weather boundary");
        const auto halfway=localCloudWeight(8750);near(halfway,.5,1e-12,"Smooth cross-fade");
        DistantClouds clouds;clouds.update(w,sim.weather,sim.global,.3);
        const auto snapshot=clouds.banks();std::array<unsigned,4> quadrants{};
        bool horizon=false;
        for(const auto& c:snapshot) {
            const double range=length(c.up-p)*w.config().radius;
            require(range>6500 && range<215000 && c.alpha>0 && c.alpha<=1 && c.width>0,"Physical cloud bank and opacity");
            if(range>90000) {horizon=true;quadrants[(dot(c.up,east(p))>0 ? 1U : 0U)+(dot(c.up,north(p))>0 ? 2U : 0U)]++;}
        }
        require(horizon && std::ranges::all_of(quadrants,[](unsigned n){return n>5;}),"All four skyline directions remain populated at a cube corner");
        clouds.invalidate();clouds.update(w,sim.weather,sim.global,.3);
        require(clouds.banks().size()==snapshot.size(),"Reproducible bank count");
        for(std::size_t i=0;i<snapshot.size();++i) near(length(clouds.banks()[i].position-snapshot[i].position),0,0,"World-anchored cloud centres on pause");
        clouds.update(w,sim.weather,sim.global,0.);require(clouds.banks().empty(),"Clear skies");
        w.modules().set(Module::Clouds,false);sim.advance(w,p,0);
        clouds.update(w,sim.weather,sim.global,.3);require(clouds.banks().empty(),"Cloud module disabled");
    });
    test("distant","Silhouette atlas has transparent gaps and macro materials retain contrast through mipmaps",[] {
        const auto atlas=makeTreeAtlas();constexpr int tile=treeTileSize,width=tile*treeAtlasTiles;
        for(int k=0;k<16;++k) {
            int filled=0;
            for(int y=0;y<tile;++y) for(int x=0;x<tile;++x) if(atlas[(k/4*tile+y)*width+k%4*tile+x][3]) ++filled;
            require(filled>tile*tile/100 && filled<tile*tile*4/5,"Each tree and forest strip has an open silhouette");
        }
        const auto mips=makeMaterialTexture(128,true);
        require(mips.size()==8 && mips.back().size==1,"Complete landscape mip chain");
        for(unsigned c:{0U,3U}) {
            unsigned low=255,high=0;const auto& mip=mips[2].rgba;
            for(std::size_t i=c;i<mip.size();i+=4) {low=std::min(low,static_cast<unsigned>(mip[i]));high=std::max(high,static_cast<unsigned>(mip[i]));}
            require(high-low>45,"Filtered rock and snow retain landform-scale contrast");
        }
    });
}
