void registerGeologyTests() {
    test("geology","Seeded plate motion and crust cover the spherical globe",[] {
        World a,b;Config config;config.seed=7;World other(config);
        std::array<bool,World::plateCount> plates{};std::array<bool,4> boundaries{};
        double ocean=0,continental=0;int oceanCount=0,continentCount=0,different=0;
        for(int i=0;i<4096;++i) {
            const auto p=point(i,4096);const auto t=a.tectonics(p);
            require(t.plate>=1 && t.plate<=plates.size() && t.neighbor>=1 && t.neighbor<=plates.size() && t.plate!=t.neighbor,"Two distinct real plates");
            near(dot(t.velocity,p),0,1e-11,"Rigid velocity is tangent");require(length(t.velocity)<=8.000001,"Plausible plate speed");
            require(t.boundaryDistance>=0 && t.thickness>5100 && t.thickness<64000,"Finite crust and distance");
            plates[t.plate-1]=true;boundaries[static_cast<unsigned>(t.boundary)]=true;
            if(t.crust==CrustKind::Oceanic) {ocean+=t.thickness;++oceanCount;}
            if(t.crust==CrustKind::Continental) {continental+=t.thickness;++continentCount;}
            if(i%13==0) {
                near(b.tectonics(p).thickness,t.thickness,0,"Reloaded seed repeats");
                different+=other.tectonics(p).plate!=t.plate;
            }
        }
        require(std::ranges::all_of(plates,[](bool v){return v;}) && std::ranges::all_of(boundaries,[](bool v){return v;}),"All plates and boundary regimes represented");
        require(different>200 && oceanCount>100 && continentCount>100 && continental/continentCount>2.5*ocean/oceanCount,"Seed changes plate map and oceanic crust is thinner");
        near(a.tectonics(direction(.4,-pi)).thickness,a.tectonics(direction(.4,pi)).thickness,1e-6,"Longitude seam closes");
        Config small=a.config();small.radius*=.5;World halfRadius(small);
        const auto reference=a.tectonics(direction(.4,.1)),scaled=halfRadius.tectonics(direction(.4,.1));
        near(scaled.thickness,reference.thickness*.5,1e-7,"Crust fits smaller planets");
        near(scaled.boundaryDistance,reference.boundaryDistance*.5,1e-7,"Geodesic distance uses the configured radius");
    });
    test("geology","Two sides of a boundary agree on motion and a continuous Moho",[] {
        World w;int crossings=0;
        for(int i=0;i<900 && crossings<24;++i) {
            Vec3 a=point(i,900),b=normalized(a+east(a)*.10);const auto owner=w.tectonics(a).plate;
            if(w.tectonics(b).plate==owner) continue;
            for(int j=0;j<31;++j) {const auto mid=normalized(a+b);if(w.tectonics(mid).plate==owner) a=mid;else b=mid;}
            const auto left=w.tectonics(a),right=w.tectonics(b);
            require(left.plate==right.neighbor && right.plate==left.neighbor,"Reciprocal boundary owners");
            require(left.boundary==right.boundary && left.boundary!=PlateBoundary::Interior,"Shared fault classification");
            near(left.boundaryDistance,0,.002,"Boundary location");near(left.closing,right.closing,1e-7,"Closure sign is independent of the side");
            near(std::hypot(left.closing,left.shear),length(left.velocity-right.velocity),1e-7,"Relative velocity resolves into normal and shear");
            // Move along the relative velocity and independently measure how far
            // it carries the neighbour into the owner's side of the bisector.
            const double step=1e-5;
            const auto ahead=w.tectonics(normalized(normalized(a+b)+(right.velocity-left.velocity)*step));
            const double signedDistance=ahead.plate==left.plate ? ahead.boundaryDistance : -ahead.boundaryDistance;
            near(signedDistance/(w.config().radius*step),left.closing,1e-4,"Positive closing speed moves the neighbour into this plate");
            near(left.thickness,right.thickness,.001,"Smooth crust thickness across the plate edge");++crossings;
        }
        require(crossings==24,"Independent crossings on the sphere");
    });
    test("geology","Erosion exposes bedding, basement, lower crust and the Moho in sequence",[] {
        World w;std::array<bool,8> exposed{};bool cut=false;
        for(int i=0;i<1000;++i) {
            const auto p=point(i,1000);const auto c=w.geology(p);const auto r=c.rockAt(c.surface);
            exposed[static_cast<unsigned>(r.rock)]=true;
            near(c.surface-c.moho(),c.tectonics.thickness,1e-8,"Depth measured below solid ground or seabed");
            require(c.sedimentThickness()<=.4*c.tectonics.thickness+.001,"Sediments lie inside the crust");
            require(c.rockAt(c.moho()).rock==Rock::Peridotite,"Upper mantle begins at the Moho");
            require(c.rockAt(c.moho()+1).rock==(c.tectonics.continentalFraction<.5 ? Rock::Gabbro : Rock::Gneiss),"Lower crust above the Moho");
            if(!cut && c.sedimentThickness()>80 && c.sedimentThickness()<c.tectonics.thickness*.35) {
                const auto lower=w.geology(p,c.surface-70);
                near(lower.basement,c.basement,1e-8,"Incision keeps absolute contacts fixed");
                require(lower.rockAt(lower.surface).rock==c.rockAt(c.surface-70).rock,"Deep sample matches the exposed cut");cut=true;
            }
        }
        for(auto rock:{Rock::Basalt,Rock::Granite,Rock::Sandstone,Rock::Shale,Rock::Limestone}) require(exposed[static_cast<unsigned>(rock)],"Sampled outcrop families");
        require(cut,"A sedimentary section was intersected");
    });
    test("geology","Karst rock, exposed material and saved geology layer share field observations",[] {
        World w;const auto tour=w.findLandmark(Landform::Karst,w.findLand());const auto cave=w.caveSite(tour.position);
        require(cave.has_value(),"Real accessible karst");const auto p=cave->directionAt(0,0);const auto c=w.geology(p);
        require(c.rockAt(cave->nodes[0].y+cave->base-2).rock==Rock::Limestone,"Carbonate host under the entrance");
        const auto s=w.climatology(p);const auto pos=p*(w.config().radius+s.elevation);
        const auto m=surfaceMaterial(s,pos,0,0,{},w.config().seed,true,true,&w);const auto rock=c.rockAt(s.elevation).color;
        const Noise n(w.config().seed^0x695c17ULL);const double grain=1+.10*n.value(pos/37)+.035*n.value(pos/3.7);
        near(m.albedo.r,rock.r*grain,1e-5,"Material uses the sampled rock");near(m.albedo.b,rock.b*grain,1e-5,"Rock palette remains coherent");
        StateFixture state;state.session.weatherLayer=static_cast<unsigned>(WeatherLayer::Geology);
        const auto saved=encodeState(state.world,state.explorer,state.simulation,state.session,73);
        require(decodeState(saved)->session.weatherLayer==state.session.weatherLayer && static_cast<unsigned>(WeatherLayer::Off)==5,"Geological view roundtrips and prior maps retain their IDs");
    });
}
