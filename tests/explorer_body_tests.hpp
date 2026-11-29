// Used inside the core test runner's anonymous namespace.
Vec3 bodyWorld(const ExplorerPose& pose,Vec3 p) {
    return pose.origin+cross(pose.forward,pose.up)*p.x+pose.up*p.y-pose.forward*p.z;
}
double soleClearance(const ExplorerPose& pose,const BootPose& boot,const BodySurface& surface) {
    const auto gap=[&](Vec3 p) {const auto world=bodyWorld(pose,p);return dot(world-surface(world),pose.up);};
    double lowest=gap(boot.sole);
    for(const auto& xy:bootOutline)
        lowest=std::min(lowest,gap(boot.sole+boot.right*xy[0]+boot.forward*xy[1]));
    return lowest;
}
void registerExplorerBodyTests() {
    test("explorer_body","Each sole meets the displayed floor through uphill, downhill and lateral travel",[] {
        const Vec3 up{0,1,0},forward{0,0,-1};
        for(const Vec3 slope : {Vec3{},Vec3{.34,0,-.28},Vec3{-.32,0,.25}}) {
            const BodySurface floor=[&](Vec3 p) {p.y=p.x*slope.x+p.z*slope.z;return p;};
            for(const Vec3 drive : {forward,-forward,Vec3{1,0,0}}) {
                ExplorerGait gait;unsigned planted[2]{},swung[2]{};
                for(int frame=0;frame<=180;++frame) {
                    const auto eye=floor(drive*(frame/60.*2.5))+up*Explorer::eyeHeight;
                    const auto pose=gait.update({eye,up,forward},1./60,floor);
                    for(int i=0;i<2;++i) {
                        const auto& foot=pose.boots[i];const double gap=soleClearance(pose,foot,floor);
                        require(gap>=-1e-8,"No part of a sole enters the plane");
                        if(foot.planted) {near(gap,0,1e-8,"Support remains on the ground during heel and toe roll");++planted[i];}
                        if(gap>.06) ++swung[i];
                        near(length(pose.hip[i]-pose.knee[i]),.46,1e-7,"Constant thigh length");
                        near(length(pose.knee[i]-pose.ankle[i]),.445,1e-7,"Constant lower leg length");
                        near(dot(foot.normal,foot.forward),0,1e-8,"Boot basis stays orthogonal");
                    }
                }
                for(int i=0;i<2;++i) require(planted[i]>50 && swung[i]>15,"Each foot supports weight and clears the slope");
            }
        }
    });
    test("explorer_body","Support pivot holds in world space across strides, head turns and stops",[] {
        const BodySurface floor=[](Vec3 p) {p.y=0;return p;};
        const Vec3 up{0,1,0},forward{0,0,-1};ExplorerGait gait;
        Vec3 eye{25000,Explorer::eyeHeight,36000};
        auto last=gait.update({eye,up,forward},0,floor);
        int locked=0,alternated=0,heel=0,toe=0;
        for(int t=0;t<240;++t) {
            eye+=forward*(2.15/120);
            const auto pose=gait.update({eye,up,forward},1./120,floor);
            for(int i=0;i<2;++i) {
                const auto& a=last.boots[i];const auto& b=pose.boots[i];
                if(!a.planted && b.planted) ++alternated;
                if(!a.planted || !b.planted) continue;
                const double rollA=dot(a.forward,Vec3{0,1,0}),rollB=dot(b.forward,Vec3{0,1,0});
                if(rollA*rollB<0) continue;
                const double pivot=rollA+rollB>0 ? -.096 : .199;
                near(length(bodyWorld(last,a.sole+a.forward*pivot)-bodyWorld(pose,b.sole+b.forward*pivot)),0,2e-7,
                     "Planted heel or toe has a stationary contact point");
                ++locked;if(rollB>.04) ++heel;if(rollB<-.04) ++toe;
            }
            last=pose;
        }
        require(locked>120 && alternated>=5 && heel>3 && toe>3,"Both phases of planted boot roll occur");
        for(int t=0;t<100;++t) last=gait.update({eye,up,forward},1./60,floor);
        const auto settled=last;
        for(int t=0;t<100;++t) {
            const auto pose=gait.update({eye,up,rotate(forward,up,radians(18)*std::sin(t*.06))},1./60,floor);
            for(int i=0;i<2;++i) {
                require(pose.boots[i].planted,"Both feet rest after the final step");
                near(length(bodyWorld(pose,pose.boots[i].sole)-bodyWorld(settled,settled.boots[i].sole)),0,1e-8,"Idle head motion leaves soles fixed");
            }
        }
        for(int t=0;t<150;++t) last=gait.update({eye,up,-forward},1./60,floor);
        require(dot(last.forward,-forward)>.87,"Shoulders follow a large turn");
        for(const auto& foot:last.boots) require(foot.planted && dot(foot.forward,Vec3{0,0,-1})>.72,"Feet replant facing the new heading");
    });
    test("explorer_body","Pose follows travelled distance at different display rates and sprint speeds",[] {
        const BodySurface floor=[](Vec3 p) {p.y=0;return p;};const Vec3 y{0,1,0},f{0,0,-1};
        const auto run=[&](int hz,double speed) {
            ExplorerGait gait;ExplorerPose pose;Vec3 eye=y*Explorer::eyeHeight;gait.update({eye,y,f},0,floor);
            for(int k=0;k<hz*2;++k) {eye+=f*(speed/hz);pose=gait.update({eye,y,f},1./hz,floor);}
            return pose;
        };
        for(double speed:{.65,2.6,7.4}) {
            const auto a=run(30,speed),b=run(120,speed);
            for(int i=0;i<2;++i) {
                require(a.boots[i].planted==b.boots[i].planted,"Refresh rate preserves the contact phase");
                near(length(a.boots[i].sole-b.boots[i].sole),0,1e-6,"Refresh rate preserves sole position");
            }
        }
    });
    test("explorer_body","Reversing or side-stepping at speed keeps the knees within reach",[] {
        const BodySurface floor=[](Vec3 p){p.y=0;return p;};
        const Vec3 up{0,1,0},forward{0,0,-1};
        for(double speed:{.5,2.5,8.}) for(Vec3 travel:{forward,Vec3{1,0,0}}) {
            ExplorerGait gait;Vec3 eye=up*Explorer::eyeHeight;
            gait.update({eye,up,forward},0,floor);
            for(int step=0;step<380;++step) {
                eye+=travel*((step>=120 && step<240 ? -speed : speed)/120);
                const auto pose=gait.update({eye,up,forward},1./120,floor);
                require(pose.pelvis.y>.73,"The pelvis stays above the knees after reversing");
                for(int i=0;i<2;++i) {
                    near(length(pose.knee[i]-pose.ankle[i]),.445,1e-7,"Shin length survives reversal");
                    if(pose.boots[i].planted) near(soleClearance(pose,pose.boots[i],floor),0,1e-8,"Support during reversal");
                }
            }
        }
    });
    test("explorer_body","World triangles distinguish cave floors, surface layer and irregular boot support",[] {
        FootingSurface mesh;
        const Vec3 a{-4,-.6,-4},b{4,.4,-4},c{4,.8,4},d{-4,.65,4};
        for(double h:{0.,8.}) {
            const Vec3 offset{0,h,0};mesh.add(a+offset,b+offset,c+offset);mesh.add(c+offset,d+offset,a+offset);
        }
        mesh.add({0,-1,0},{0,3,0},{0,7,0});
        near(*mesh.height({0,0,0}),.1,1e-9,"Shared triangle edge");
        near(*mesh.height({0,7.5,0}),8.1,1e-9,"Overlapping surface is selected at its own elevation");
        require(!mesh.height({32,0,2}) && !mesh.height({100,0,1}),"Uncovered location requests analytic fallback");
        const BodySurface ground=[&](Vec3 p) {p.y=mesh.height(p).value();return p;};ExplorerGait gait;
        for(int k=0;k<100;++k) {
            const auto g=ground({-.5+k*.01,0,-.05});
            const auto pose=gait.update({g+Vec3{0,Explorer::eyeHeight,0},{0,1,0},{0,0,-1}},1./60,ground);
            for(const auto& boot:pose.boots) {
                const auto gap=soleClearance(pose,boot,ground);
                require(gap>=-1e-9,"A sole spanning two slopes clears both triangle surfaces");
                if(boot.planted) near(gap,0,1e-9,"Contact retained on triangle seam");
            }
        }
    });
    test("explorer_body","Explorer follows a generated snowy valley across a terrain mesh rebase",[] {
        World world;const auto place=world.findLandmark(Landform::MountainValley,world.findLand());
        Explorer walker(world);Hydrology water(world,place.position);walker.teleport(world,place.position,&water);
        const auto radius=world.config().radius;
        auto snapshot=[&] {return makeTerrainMesh(world,water,walker.up(),walker.altitude(),79*86400);};
        auto mesh=snapshot();
        const auto floor=[&](Vec3 point) {
            const auto origin=mesh.anchor*radius,delta=point-origin;
            const Vec3 q{dot(delta,mesh.east),dot(delta,mesh.anchor),dot(delta,mesh.north)};
            const auto y=mesh.footing.height(q);require(y.has_value(),"A visible valley triangle supports the boot");
            return origin+mesh.east*q.x+mesh.anchor*(*y)+mesh.north*q.z;
        };
        const auto poseAt=[&](ExplorerGait& gait,double dt) {
            return gait.update({walker.up()*(radius+walker.altitude()),walker.up(),walker.horizontalForward(),walker.grounded()},dt,floor);
        };
        int contacts=0,swings=0;ExplorerGait gait;poseAt(gait,0);
        for(int frame=0;frame<100;++frame) {
            walker.update(world,{1,0,0,false,false},1./60,&water);
            const auto pose=poseAt(gait,1./60);
            for(const auto& b:pose.boots) {
                const double gap=soleClearance(pose,b,floor);
                if(b.planted) {near(gap,0,2e-6,"Boot rests on the displayed snow surface");++contacts;}
                else if(gap>.04) ++swings;
            }
            if(frame==50) {
                mesh=snapshot();
                const auto rebased=poseAt(gait,0);
                for(int j=0;j<2;++j) {
                    const auto offset=bodyWorld(rebased,rebased.boots[j].sole)-bodyWorld(pose,pose.boots[j].sole);
                    near(length(offset-pose.up*dot(offset,pose.up)),0,.002,"Mesh adoption preserves footprint coordinates");
                }
            }
        }
        require(contacts>70 && swings>15,"Navigation produces alternating grounded steps in the actual valley");
    });
    test("explorer_body","Flight clears body and shadow mesh and landing plants fresh boots",[] {
        int samples=0;const BodySurface floor=[&](Vec3 p){++samples;p.y=0;return p;};
        BodyFrame frame{{0,Explorer::eyeHeight,0},{0,1,0},{0,0,-1}};ExplorerGait gait;
        auto pose=gait.update(frame,0,floor);std::vector<BodyFace> mesh;makeExplorerMesh(pose,mesh);
        require(samples>0 && mesh.size()>100,"A procedural body is built on the surface");
        int jacket=0,jeans=0,leather=0,head=0;
        for(const auto& face:mesh) {
            if(face.head) {++head;continue;}
            const auto c=face.color;if(c.g>c.r && c.g>c.b) ++jacket;
            if(c.b>c.g && c.g>c.r) ++jeans;
            if(c.r>c.g && c.g>c.b && face.vertices[0].point.y<.25) ++leather;
            for(const auto& v:face.vertices) near(length(v.normal),1,1e-8,"Finite unit surface normal");
        }
        require(jacket && jeans && leather && head,"Clothing, boots and shadow-only head are present");
        samples=0;frame.flying=true;frame.eye.x=8000;pose=gait.update(frame,.1,floor);makeExplorerMesh(pose,mesh);
        require(!pose.visible && mesh.empty() && samples==0,"Flight clears all geometry and skips contact queries");
        frame.flying=false;frame.grounded=false;
        for(bool swimming:{false,true}) {
            frame.swimming=swimming;pose=gait.update(frame,.1,floor);
            require(pose.visible && !pose.boots[0].planted && !pose.boots[1].planted && samples==0,"Air and open water have no solid contact");
        }
        frame.swimming=false;frame.grounded=true;pose=gait.update(frame,.05,floor);
        for(const auto& boot:pose.boots) {
            require(boot.planted && length(bodyWorld(pose,boot.sole)-Vec3{8000,0,0})<.3,"Landing anchors both feet at the new location");
            near(soleClearance(pose,boot,floor),0,1e-8,"Landed sole touches the floor");
        }
    });
}
