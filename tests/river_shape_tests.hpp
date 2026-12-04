void registerRiverShapeTests() {
    test("river_shape","Five navigable size classes grow with catchment discharge",[] {
        World w;const auto network=w.waterNetwork();const auto nearLand=w.findLand();
        double width=0,discharge=0;
        for(const auto name:{"stream","small","river","major","great"}) {
            const auto site=network->find(*riverKind(name),nearLand);
            const auto wet=network->sample(site.center);
            require(wet.wet && !network->sample(site.bank).wet,"River visit reaches a dry bank next to real water");
            require(wet.width>width*1.5 && wet.discharge>discharge,"Width and flow distinguish successive size classes");
            width=wet.width;discharge=wet.discharge;
        }
        require(width>400 && discharge>3000,"The trunk river carries thousands of cubic metres per second");
    });
    test("river_shape","Bedrock, bend direction and bars change the banks while conserving wetted area",[] {
        RiverPoint p;p.width=420;p.depth=7;p.leftRock=.95;p.rightRock=.1;
        const auto rock=riverProfile(p);
        require(rock.leftGrade>5*rock.rightGrade && rock.leftRun<rock.rightRun,"Hard bank exposes a steeper and narrower face");
        p.leftRock=p.rightRock=.5;p.bend=.9;
        const auto bend=riverProfile(p);p.bend=-.9;
        const auto mirrored=riverProfile(p);
        near(bend.rightGrade,mirrored.leftGrade,1e-12,"The cut bank changes sides on a reverse bend");
        require(bend.rightGrade>bend.leftGrade,"Outer bank is steeper");
        p.barStation=-.08;p.barRadius=.20;
        for(double strength:{0.,.6,1.,1.4,2.1}) {
            p.barStrength=strength;const auto section=riverProfile(p);
            const auto knots=section.waterKnots();
            require(std::is_sorted(knots.begin(),knots.end()),"Water rows stay in cross-section order");
            near(section.bedOffset(-.5),0,1e-10,"Right shoreline");near(section.bedOffset(.5),0,1e-10,"Left shoreline");
            if(strength>1) {
                require(knots[4]>knots[3] && section.bedOffset(section.barCenter)>0,"The island has a dry crest");
                near(section.bedOffset(knots[3]),0,1e-10,"Right channel ends at island");
                near(section.bedOffset(knots[4]),0,1e-10,"Left channel starts at island");
            }
            for(double track:{-.4,-.01,.01,.4}) require(section.bedOffset(section.streamline(track))<0,
                "Flow tracers bend around the shoal and stay in their own wet arm");
            double area=0;constexpr int n=4000;
            for(int i=0;i<n;++i) area+=std::max(0.,-section.bedOffset((i+.5)/n-.5))*p.width/n;
            near(area,.8*p.width*p.depth,.001,"Both wet arms jointly preserve bankfull area across an emerging bar");
        }
    });
    test("river_shape","An island splits both the rendered water and the currents around dry walkable ground",[] {
        World w;const auto network=w.waterNetwork();const auto site=network->find(RiverKind::Island,w.findLand());
        const auto crest=network->sample(site.island);const double radius=w.config().radius;
        Hydrology water(w,site.island);
        require(crest.island && !crest.wet && w.surface(site.island)>crest.level+1,"Island crest stands above river level");
        require(!liquidAt(w,&water,nullptr,site.island).present,"Local runoff and swimming queries keep the island dry");
        Explorer walker(w);walker.teleport(w,site.island,&water);walker.update(w,{},.1,&water);
        require(!walker.swimming() && !walker.underwater(),"An explorer can stand on the island");
        const auto left=normalized(cross(crest.center,crest.downstream));
        bool lastWet=false;int arms=0;double flux=0,turn=0;
        for(int i=0;i<800;++i) {
            const auto p=normalized(crest.center+left*((-.5+(i+.5)/800)*crest.width/radius));
            const auto r=network->sample(p);const auto liquid=liquidAt(w,&water,nullptr,p);
            if(r.wet) {
                require(liquid.present && liquid.river && dot(liquid.current,crest.downstream)>0,"Both arms carry downstream water");
                flux+=r.depth*dot(r.current,crest.downstream)*crest.width/800;
                turn=std::max(turn,std::abs(dot(liquid.current,left)));
                if(!lastWet) ++arms;
            }
            lastWet=r.wet;
        }
        require(arms==2 && turn>.001,"The current turns into two disjoint wet channels");
        near(flux,crest.discharge,.012*crest.discharge,"Integrated flow around the island");
        unsigned rows=0;
        for(const auto& strip:network->waterStrips(site.island,network->nearby(site.island,700)))
            if(strip.columns==8) for(const auto& row:strip.rows) {
                const auto& v=row.vertices;
                if(v[4].lateral-v[3].lateral<9 || length(v[3].up-site.island)*radius>400) continue;
                require(v[1].depth>0 && v[6].depth>0,"Mesh draws water on both sides");
                const auto dry=normalized(v[3].up+v[4].up);
                require(network->sample(dry).island && w.elevation(dry)>row.level,"Water strip leaves its centre gap on emerged ground");
                ++rows;
            }
        require(rows>3,"More than one rendered water row follows the island");
    });
    test("river_shape","Meanders use continuous tangents and major globe lines follow the exposed river",[] {
        World w;const auto atlas=w.waterNetwork();const auto lines=atlas->mapLines(true);
        require(!lines.empty() && lines.size()<atlas->mapLines(false).size(),"Ordinary globe selects only high discharge");
        std::size_t n=0;unsigned bent=0,curved=0;const double radius=w.config().radius;
        for(std::size_t r=0;r<atlas->reaches().size();++r) {
            const auto& reach=atlas->reaches()[r];const auto& points=reach.points;
            for(const auto& [first,last]:reach.surface) {
                if(points[last].discharge<globeRiverDischarge) continue;
                const auto& line=lines.at(n++);auto j=first;
                while(j+1<last && points[j+1].discharge<globeRiverDischarge) ++j;
                const double t=points[j].discharge<globeRiverDischarge ?
                    (globeRiverDischarge-points[j].discharge)/(points[j+1].discharge-points[j].discharge) : 0.;
                near(length(line.points.front()-atlas->point(r,j,t).up)*radius,0,.001,"Map starts at physical discharge threshold");
                near(length(line.points.back()-atlas->point(r,last-1,1).up)*radius,0,.001,"Map ends on the same exposed reach");
                if(j+2>=last) continue;
                const auto previous=atlas->point(r,j,1),next=atlas->point(r,j+1,0);
                near(length(previous.left-next.left),0,1e-8,"Continuous bank normals through drainage knots");
                near(length(line.points[1]-next.up)*radius,0,.001,"Interior globe vertex lies on real meander");
                if(length(next.up-points[j+1].up)*radius>30) ++bent;
                const auto mid=atlas->point(r,j+1,.5),end=atlas->point(r,j+1,1);
                const double chord=length(end.up-next.up);
                if(length(mid.up-next.up)+length(end.up-mid.up)>chord*1.01) ++curved;
            }
        }
        require(lines.size()==n && bent>20 && curved>10,"Wide rivers bend between drainage stations across the globe");
    });
    test("river_shape","Both large river visits appear on the ordinary globe",[] {
        World w;const auto atlas=w.waterNetwork();const auto lines=atlas->mapLines(true);
        for(auto kind:{RiverKind::Major,RiverKind::Great}) {
            const auto site=atlas->find(kind,w.findLand());
            require(site.discharge>=globeRiverDischarge,"The map includes the selected size class");
            double nearest=w.config().radius;
            for(const auto& line:lines) for(std::size_t i=1;i<line.points.size();++i) {
                const auto a=line.points[i-1],edge=line.points[i]-a;
                const double span=dot(edge,edge);if(span<1e-20) continue;
                const double t=clamp(dot(site.center-a,edge)/span,0.,1.);
                nearest=std::min(nearest,length(site.center-normalized(a+edge*t))*w.config().radius);
            }
            require(nearest<2.5*site.width,"The globe stroke passes through the visited river valley");
        }
    });
    test("river_shape","Distant terrain leaves a narrow meander visible from the air",[] {
        World w;const auto atlas=w.waterNetwork();const auto site=atlas->find(RiverKind::River,w.findLand());
        Hydrology water(w,site.center);
        const auto mesh=makeTerrainMesh(w,water,site.center,w.surface(site.center)+80,79*86400);
        unsigned checked=0,visible=0;
        for(const auto& strip:mesh.riverStrips) {
            const auto& row=strip.rows[strip.rows.size()/2];
            const auto p=(row.vertices[0].base+row.vertices[strip.columns-1].base)*.5;
            const double range=std::hypot(p.x,p.z);
            if(strip.columns!=4 || range<100 || range>1400 || row.vertices[0].depth>.01) continue;
            bool covered=false;
            for(std::size_t i=0;i<mesh.terrain.size();i+=3) {
                const auto a=mesh.terrain[i].position,b=mesh.terrain[i+1].position-a,c=mesh.terrain[i+2].position-a;
                const auto d=p-a;const double det=b.x*c.z-b.z*c.x;
                if(std::abs(det)<1e-9) continue;
                const double u=(d.x*c.z-d.z*c.x)/det,v=(b.x*d.z-b.z*d.x)/det;
                if(u>=0 && v>=0 && u+v<=1) {covered=true;if(a.y+u*b.y+v*c.y<p.y) ++visible;break;}
            }
            require(covered,"Terrain exists under each tested water strip");++checked;
        }
        require(checked>=8 && visible>=checked*.95,"River remains open through at least 95 percent of distant samples");
    });
}
