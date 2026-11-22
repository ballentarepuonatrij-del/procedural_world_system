void registerCausticTests() {
    test("caustics","Snell refraction preserves angles and total internal reflection",[] {
        const auto ray=refractLight({.6,0,-.8},{0,0,1},1,1.333);
        near(ray.x,.6/1.333,1e-12,"Snell sine ratio");near(length(ray),1,1e-12,"Unit transmitted ray");require(ray.z<0,"Ray enters water");
        near(length(refractLight({.9,0,-std::sqrt(.19)},{0,0,1},1.333,1)),0,0,"Beyond critical angle there is total internal reflection");
    });
    test("caustics","Flat water is uniform ripples focus light and energy is conserved",[] {
        CausticMap map;const auto sun=normalized(Vec3{.3,.2,1});map.update(sun,12,0,false,42);
        for(auto v:map.intensity()) near(v,1,2e-6,"Flat receiver receives uniform flux");
        map.update(sun,12,1,false,42);double sum=0;float peak=0;for(auto v:map.intensity()) {require(std::isfinite(v) && v>=0,"Finite nonnegative flux");sum+=v;peak=std::max(peak,v);}
        near(sum/(CausticMap::size*CausticMap::size),1,1e-6,"Splatting conserves incident energy");require(peak>1.5,"Ripple curvature focuses rays");
        const auto before=map.intensity();map.update(sun,12,1,false,42);require(before==map.intensity(),"Paused time is deterministic");map.update(sun,12.4,1,false,42);require(before!=map.intensity(),"Water pattern animates");
        map.update(sun,12,1,true,42);const auto frozen=map.intensity();map.update(sun,200,1,true,42);require(frozen==map.intensity(),"Frozen optical surface stays stationary");
    });
    test("caustics","Water and ice make distinct irregular fields for each planet",[] {
        constexpr int n=CausticMap::size;const auto sun=normalized(Vec3{.3,.2,1});CausticMap map;
        for(bool frozen:{false,true}) {
            map.update(sun,0,1,frozen,42);const auto a=map.intensity();
            map.update(sun,0,1,frozen,119);const auto b=map.intensity();
            double energyA=0,energyB=0;
            for(int i=0;i<n*n;++i) {energyA+=std::pow(a[i]-1,2);energyB+=std::pow(b[i]-1,2);}
            require(energyA>0 && energyB>0,"Both maps contain contrast");
            for(int y=0;y<n;y+=2) for(int x=0;x<n;x+=2) {
                double same=0,other=0;
                for(int j=0;j<n;++j) for(int i=0;i<n;++i) {
                    const auto shifted=((j+y)%n)*n+(i+x)%n;
                    const double value=a[j*n+i]-1;same+=value*(a[shifted]-1);other+=value*(b[shifted]-1);
                }
                if(std::hypot(std::min(x,n-x),std::min(y,n-y))>10)
                    require(same/energyA<.6,"No strongly repeating sublattice of highlights");
                require(other/std::sqrt(energyA*energyB)<.6,"Changing the world changes more than a translation");
            }
            map.update(sun,0,1,frozen,42);require(map.intensity()==a,"Returning to a seed restores every ray");
        }
        const auto ice=map.intensity();map.update(sun,0,1,false,42);const auto water=map.intensity();
        require(water!=ice,"Ice and liquid have distinct optical surfaces at rest");
        const auto change=[&](double time) {
            map.update(sun,time,1,false,42);double error=0;
            for(int i=0;i<n*n;++i) error+=std::pow(map.intensity()[i]-water[i],2);
            return error;
        };
        const double small=change(.02),large=change(.8);
        require(small>0 && small<.03*large,"Small time steps move existing highlights continuously");
    });
    test("caustics","Night dry ground deep water mud and opaque ice suppress caustics",[] {
        CausticMap map;map.update({0,0,-1},0,1,false,1);for(auto value:map.intensity()) near(value,0,0,"No sunlight at night");
        near(causticTransmission(-1,1,0,1),0,0,"Above water");near(causticTransmission(30,1,0,1),0,0,"Deep water");near(causticTransmission(2,0,0,1),0,0,"Opaque lid");near(causticTransmission(2,1,0,0),0,0,"Night");
        require(causticTransmission(2,1,20,1)<causticTransmission(2,1,0,1)*.01,"Turbidity attenuates submerged light");
    });
    test("caustics","Optical mask follows water height phase change and module switches",[] {
        World w;const auto p=w.landscape()->patch(w.findLandmark(Landform::Pond,w.findLand()).position)->anchor;Simulation s(w,p,79*86400);
        const auto open=waterOpticsMap(w,s.water);require(open.wet && !open.hasIce,"Temperate pond is liquid");
        s.water.setIceExperiment(IceExperiment::Freeze);s.water.previewIce(w,s.weather,72*3600);const auto frozen=waterOpticsMap(w,s.water);
        require(frozen.hasIce && frozen.pixels!=open.pixels,"Phase change invalidates receiver optics");
        const std::size_t index=(32*64+32)*4;const auto& c=s.water.grid().cells[32*64+32];
        near(frozen.levelBase+frozen.pixels[index]/65535.*frozen.levelRange,c.reservoirLevel-c.ice.frozen,frozen.levelRange/65535.,"Map uses the underside of floating ice");
        require(frozen.pixels[index+2]<open.pixels[index+2],"Ice absorbs transmitted light");
        w.modules().set(Module::Ice,false);s.water.synchronize(w,p);require(!waterOpticsMap(w,s.water).hasIce,"No stale lid after module toggle");
        w.modules().set(Module::InlandWaters,false);w.modules().set(Module::Rivers,false);w.modules().set(Module::Ocean,false);w.modules().set(Module::Hydrology,false);s.water.synchronize(w,p);
        require(!waterOpticsMap(w,s.water).wet,"No optics from disabled reservoirs");
    });
}
