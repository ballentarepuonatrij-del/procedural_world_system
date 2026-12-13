// Used inside the core test runner's anonymous namespace.
Vec3 bodyWorld(const ExplorerPose& pose,Vec3 p) {
    return pose.origin+cross(pose.forward,pose.up)*p.x+pose.up*p.y-pose.forward*p.z;
}
double soleClearance(const ExplorerPose& pose,const BootPose& boot,const BodySurface& surface) {
    const auto gap=[&](Vec3 p) {const auto world=bodyWorld(pose,p);return dot(world-surface(world).support,pose.up);};
    double lowest=gap(boot.sole);
    for(const auto& xy:bootOutline)
        lowest=std::min(lowest,gap(boot.sole+boot.right*xy[0]+boot.forward*xy[1]));
    return lowest;
}
void registerExplorerBodyTests() {
    test("explorer_body","Crosshair uses the current actor triangles and respects opaque foreground",[] {
        const BodySurface floor=[](Vec3 p){p.y=0;return p;};
        const Vec3 up{0,1,0},x{0,0,-1},z{1,0,0},base{5,120,-6};
        const auto pose=standingOpponent({up*Explorer::eyeHeight,up,-z},.7,floor);
        std::vector<BodyFace> faces;makeExplorerMesh(pose,faces,BodyStyle::Opponent);
        std::vector<Triangle> triangles;
        for(const auto& f:faces) triangles.push_back({f.vertices[0].point,f.vertices[1].point,f.vertices[2].point});
        const auto probe=[&](double lateral,double height) {
            return SurfaceRay(base+up*height+x*lateral-z*3,z,.08);
        };
        auto gap=probe(0,.27);
        gap.opponent(triangles,base,x,up,z);
        require(!gap.closest(),"Air between the boots stays clear");
        auto centre=probe(0,1.25);
        centre.opponent(triangles,base,x,up,z);
        require(centre.closest() && centre.closest()->kind==SurfaceKind::Opponent,"Visible torso");
        const auto& hit=*centre.closest();
        require(hit.distance>2.7 && hit.distance<3 && dot(hit.normal,z)<0,"Front surface faces the eye");
        near(length(hit.point-(base+up*1.25+z*(hit.distance-3))),0,1e-10,"Actor transform round trip");
        for(bool actorFirst:{false,true}) {
            auto ray=probe(0,1.25);
            if(actorFirst) ray.opponent(triangles,base,x,up,z);
            ray.consider({4,120,-8},{4,123,-6},{4,120,-4},SurfaceKind::Stone,4242);
            if(!actorFirst) ray.opponent(triangles,base,x,up,z);
            require(ray.closest() && ray.closest()->id==4242,"Foreground occlusion is independent of draw order");
            near(ray.closest()->distance,2,1e-10,"Distance stops at foreground");
        }
    });
    test("explorer_body","Passive actor breathes with both soles on the slope and has a visible head",[] {
        const BodySurface slope=[](Vec3 v) {v.y=.29*v.x+.16*v.z;return v;};
        const BodyFrame frame{{0,Explorer::eyeHeight,0},{0,1,0},{0,0,-1}};
        const auto start=standingOpponent(frame,0,slope),next=standingOpponent(frame,1,slope);
        for(int i=0;i<2;++i) {
            require(start.boots[i].planted && next.boots[i].planted,"Stationary boots");
            near(soleClearance(next,next.boots[i],slope),0,1e-8,"Sole meets the slope");
            near(length(next.boots[i].sole-start.boots[i].sole),0,1e-8,"No drift");
            require(length(start.shoulder[i]-next.shoulder[i])>.003,"Idle upper body motion");
            require(next.wrist[i].y<next.pelvis.y && next.hands[i].grip==0,"Arms remain relaxed");
        }
        std::vector<BodyFace> faces;
        makeExplorerMesh(next,faces,BodyStyle::Opponent);
        unsigned head=0;double highest=0;
        for(const auto& f:faces) {
            if(f.head) ++head;
            require(f.material!=BodyMaterial::Bronze,"Actor has no equipped gear");
            for(const auto& vertex:f.vertices) {
                near(length(vertex.normal),1.,1e-7,"Unit normals");
                require(std::isfinite(length(vertex.point)),"Finite mesh");
                highest=std::max(highest,vertex.point.y);
            }
        }
        require(head>200 && highest>1.72 && highest<1.90,"Full standing figure");
    });
    test("explorer_body","Each sole meets the displayed floor through uphill, downhill and lateral travel",[] {
        const Vec3 up{0,1,0},forward{0,0,-1};
        for(const Vec3 slope : {Vec3{},Vec3{.34,0,-.28},Vec3{-.32,0,.25}}) {
            const BodySurface floor=[&](Vec3 p) {p.y=p.x*slope.x+p.z*slope.z;return p;};
            for(const Vec3 drive : {forward,-forward,Vec3{1,0,0}}) {
                ExplorerGait gait;unsigned planted[2]{},swung[2]{};
                for(int frame=0;frame<=180;++frame) {
                    const auto eye=floor(drive*(frame/60.*2.5)).support+up*Explorer::eyeHeight;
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
            const auto g=ground({-.5+k*.01,0,-.05}).support;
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
            const auto hit=mesh.footing.sample(q);require(hit.has_value(),"A visible valley triangle supports the boot");
            return BodyContact{origin+mesh.east*q.x+mesh.anchor*hit->support()+mesh.north*q.z,hit->snowSink};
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
                if(b.planted) {
                    near(gap,0,2e-6,"Boot rests on the load-bearing snow layer");
                    require(floor(bodyWorld(pose,b.sole)).snowSink>.10,"Boot sinks below the snowy valley mesh");
                    ++contacts;
                }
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
    test("explorer_body","Boots sink through shallow snow, bear weight in deeper snow and clear it on a step",[] {
        const Vec3 up{0,1,0},forward{0,0,-1};
        for(const double depth:{0.,.035,.13,.38}) {
            FootingSurface mesh;
            const Vec3 depths{depth,depth,depth};
            mesh.add({-8,depth,-8},{8,depth,-8},{8,depth,8},depths);
            mesh.add({-8,depth,-8},{8,depth,8},{-8,depth,8},depths);
            const double sink=std::min(depth,.18);
            const BodySurface floor=[&](Vec3 p) {
                const auto hit=mesh.sample(p).value();
                near(hit.top,depth,1e-9,"Rendered snow top is preserved");
                near(hit.snowSink,sink,1e-9,"Compression is limited by snow and ground");
                p.y=hit.support();return BodyContact{p,hit.snowSink};
            };
            ExplorerGait gait;double lifted[2]{};int contacts=0;
            for(int k=0;k<150;++k) {
                const auto eye=up*(Explorer::eyeHeight+depth-sink)+forward*(k/60.*1.3);
                const auto pose=gait.update({eye,up,forward},1./60,floor);
                for(int j=0;j<2;++j) {
                    const auto& boot=pose.boots[j];const double gap=soleClearance(pose,boot,floor);
                    if(boot.planted) {near(gap,0,1e-8,"Weighted sole reaches the compressed layer");++contacts;}
                    else lifted[j]=std::max(lifted[j],gap-sink);
                    require(gap>=-1e-8,"A boot never sinks below the firm layer");
                }
            }
            require(contacts>100 && lifted[0]>.055 && lifted[1]>.055,"Each boot clears the snow in swing");
        }
        FootingSurface patch;
        patch.add({0,0,0},{4,.28,0},{0,0,4},{0,.28,0});
        patch.add({0,-3,0},{4,-3,0},{0,-3,4}); // underground floor
        near(patch.sample({2,0,1})->snowSink,.14,1e-9,"Patchy snow interpolates within the triangle");
        near(patch.sample({2,-3,1})->snowSink,0,1e-9,"The cave floor does not inherit the snow above");
    });
    test("explorer_body","Raising, reversing and lowering preserve arm lengths and planted feet",[] {
        const BodySurface floor=[](Vec3 p){p.y=0;return p;};
        const auto gesture=[&](int hz) {
            ExplorerGait gait;BodyFrame f{{0,Explorer::eyeHeight,0},{0,1,0},{0,0,-1}};
            const auto rest=gait.update(f,0,floor);
            auto last=rest;std::vector<ExplorerPose> samples;
            for(int k=0;k<3*hz;++k) {
                f.hands=k<hz/5 || (k>=hz/3 && k<hz*3/2) ? HandMode::Empty : HandMode::Lowered;
                const auto p=gait.update(f,1./hz,floor);
                require(p.handLift>=0 && p.handLift<=1,"Reach stays bounded through reversals");
                for(int i=0;i<2;++i) {
                    near(length(p.elbow[i]-p.shoulder[i]),.305,1e-7,"Upper arm keeps its length");
                    near(length(p.wrist[i]-p.elbow[i]),.272,1e-7,"Forearm keeps its length");
                    near(length(p.boots[i].sole-rest.boots[i].sole),0,1e-8,"Hand motion leaves the feet planted");
                    require(length(p.wrist[i]-last.wrist[i])*hz<5,"The wrist follows a continuous arc");
                }
                if((k+1)%(hz/30)==0) samples.push_back(p);
                last=p;
            }
            require(samples[5].handLift>.5 && samples[9].handLift<samples[5].handLift,"A second press reverses a partial lift");
            require(samples[44].handLift>.999 && last.handLift==0,"Both endpoints settle");
            for(int i=0;i<2;++i) near(length(last.wrist[i]-rest.wrist[i]),0,1e-8,"Wrists return to the sides");
            return samples;
        };
        const auto slow=gesture(30),fast=gesture(120);
        for(std::size_t k=0;k<slow.size();++k) for(int i=0;i<2;++i)
            near(length(slow[k].wrist[i]-fast[k].wrist[i]),0,1e-6,"Actual time determines the gesture");
    });
    test("explorer_body","Raised hands breathe, articulate independently and follow the gaze with some lag",[] {
        ExplorerGait gait;BodyFrame f{{0,Explorer::eyeHeight,0},{0,1,0},{0,0,-1}};
        const BodySurface floor=[](Vec3 p){p.y=0;return p;};
        f.hands=HandMode::Empty;ExplorerPose p;
        for(int k=0;k<90;++k) p=gait.update(f,1./60,floor);
        const auto start=p;
        for(int k=0;k<45;++k) p=gait.update(f,1./60,floor);
        for(int i=0;i<2;++i) {
            const double drift=length(p.wrist[i]-start.wrist[i]);
            require(drift>.002 && drift<.04,"Breathing moves each wrist slightly at rest");
            const auto& a=start.hands[i];const auto& b=p.hands[i];
            require(b.curl[4]>b.curl[1] && std::abs((a.curl[1]-b.curl[1])-(a.curl[4]-b.curl[4]))>.01,
                    "Index and little finger move by different amounts");
        }
        f.lookPitch=radians(35);f.forward=rotate(f.forward,f.up,radians(-24));
        const auto first=gait.update(f,1./120,floor);
        for(int k=0;k<70;++k) p=gait.update(f,1./60,floor);
        for(int i=0;i<2;++i) {
            const auto target=bodyWorld(p,p.wrist[i]);
            require(length(target-bodyWorld(first,first.wrist[i]))>.10,"Hands catch up after a sudden turn");
            require(dot(target-f.eye,f.forward)>.28,"Raised wrists reach in front of the new heading");
        }
    });
    test("explorer_body","Hand geometry clears the centre of the view and lowers out of sight",[] {
        const BodySurface floor=[](Vec3 p){p.y=0;return p;};
        std::vector<BodyFace> mesh;
        for(double pitch:{-88.,-45.,0.,45.,88.}) {
            ExplorerGait gait;BodyFrame f{{0,Explorer::eyeHeight,0},{0,1,0},{0,0,-1}};
            f.lookPitch=radians(pitch);
            const auto eye=f.eye+f.forward*headLean(f.lookPitch);
            const auto look=rotate(f.forward,{1,0,0},f.lookPitch),up=cross({1,0,0},look);
            for(bool raised:{true,false}) {
                f.hands=raised ? HandMode::Empty : HandMode::Lowered;ExplorerPose p;
                for(int k=0;k<90;++k) p=gait.update(f,1./60,floor);
                makeExplorerMesh(p,mesh);
                bool visible[2]{};
                for(const auto& face:mesh) {
                    if(face.head || face.material!=BodyMaterial::Ordinary || face.color.r<.5f) continue; // Bare hands, excluding clothing and boots.
                    for(const auto& v:face.vertices) {
                        near(length(v.normal),1,1e-7,"Each finger has a unit normal");
                        const auto delta=v.point-eye;
                        const double depth=dot(delta,look),halfHeight=depth*std::tan(radians(36));
                        const bool inside=depth>.25 && std::abs(dot(delta,up))<halfHeight && std::abs(delta.x)<halfHeight*1.6;
                        if(inside) visible[delta.x>0]=true;
                        if(raised) require(inside && std::abs(delta.x)>.16*halfHeight,"Both hands frame a clear view");
                    }
                }
                if(raised) require(visible[0] && visible[1],"Both hands are visible at every pitch");
                else if(pitch==0) require(!visible[0] && !visible[1],"Lowered hands clear the forward view");
            }
        }
    });
    test("explorer_body","Fingers keep their proportions and the thumb passes outside the fingertips",[] {
        const BodySurface floor=[](Vec3 p){p.y=0;return p;};
        ExplorerGait gait;BodyFrame f{{0,Explorer::eyeHeight,0},{0,1,0},{0,0,-1}};
        const auto rest=poseFingers(gait.update(f,0,floor),1);
        const auto size=[](const FingerPose& d){return length(d.pip-d.base)+length(d.dip-d.pip)+length(d.tip-d.dip);};
        require(size(rest[2])>size(rest[3]) && size(rest[3])>size(rest[1]) && size(rest[1])>size(rest[4]),
                "Middle and ring fingers reach farther than index and little fingers");
        for(int j=1;j<=3;++j) require(rest[4].radius<.9*rest[j].radius,"Slim little finger");
        int partial[2]{},closed[2]{};
        for(int k=0;k<620;++k) {
            f.hands=k<43 || (k>=62 && k<340) ? HandMode::Sword : HandMode::Empty;
            const auto pose=gait.update(f,1./120,floor);
            for(int i=0;i<2;++i) {
                const auto digits=poseFingers(pose,i);
                const auto& thumb=digits[0];
                for(int j=0;j<5;++j) near(size(digits[j]),size(rest[j]),1e-8,"Rigid finger segments");
                if(pose.hands[i].grip==0) continue;
                if(pose.hands[i].grip<1) ++partial[i];
                else {
                    ++closed[i];
                    const auto reach=[&](int j){return dot(digits[j].tip-pose.wrist[i],pose.hands[i].forward);};
                    require(reach(2)<reach(3) && reach(3)<reach(1) && reach(1)<reach(4),
                            "Closed fingertips follow an arch back towards the wrist");
                }
                // Check the thumb joints and pad against each finger segment,
                // allowing for the narrower, rounded ends of the digits.
                for(auto q:{thumb.pip,thumb.dip,thumb.dip+(thumb.tip-thumb.dip)*.60,thumb.tip}) {
                    for(int j=1;j<=4;++j) {
                        const auto& d=digits[j];
                        auto a=d.base;
                        for(auto b:{d.pip,d.dip,d.tip}) {
                            const auto line=b-a;
                            const auto closest=a+line*clamp(dot(q-a,line)/dot(line,line),0.,1.);
                            require(length(q-closest)>.62*(thumb.radius+d.radius),"Thumb clears the curled fingers");
                            a=b;
                        }
                    }
                }
            }
        }
        for(int i=0;i<2;++i) require(partial[i]>20 && closed[i]>20,"Both hands close and release");
    });
    test("explorer_body","Reversing a selection keeps the sword on the axis of the scabbard until clear",[] {
        const BodySurface floor=[](Vec3 p){p.y=0;return p;};
        const auto exercise=[&](int hz) {
            ExplorerGait gait;BodyFrame f{{0,Explorer::eyeHeight,0},{0,1,0},{0,0,-1}};
            f.lookPitch=radians(-79);
            auto previous=gait.update(f,0,floor);std::vector<double> phases;
            int leaving=0,returning=0;
            for(int k=0;k<5*hz;++k) {
                f.hands=k<hz*4/5 || (k>=hz*11/10 && k<3*hz) ? HandMode::Sword : HandMode::Empty;
                const auto p=gait.update(f,1./hz,floor);
                const auto& g=p.gear;const auto& blade=g.sword;
                if((k+1)%(hz/30)==0) phases.push_back(g.phase);
                if(g.phase<=SwordPose::clearCase) {
                    const auto delta=blade.origin-g.scabbard.origin;
                    near(length(cross(delta,g.scabbard.axis)),0,1e-7,"No lateral separation inside the case");
                    near(dot(blade.across,g.scabbard.across),1,1e-7,"No twist inside the case");
                    if(g.phase<=SwordPose::leaveCase) near(length(delta),0,1e-7,"Fully seated before the fingers open");
                    else {
                        require(p.hands[0].grip>.98 && p.hands[1].grip>.98,"Both hands make contact before the slide");
                        if(g.phase>previous.gear.phase) ++leaving;else ++returning;
                    }
                }
                if(g.phase>=SwordPose::leaveCase) {
                    const auto palm=p.wrist[1]+p.hands[1].forward*.073-p.hands[1].dorsal*.032;
                    near(length(palm-blade.at(-SwordPose::handleOffset)),0,1e-6,"No sliding through the palm");
                    for(int i=0;i<2;++i) {
                        const auto direction=normalized(p.wrist[i]-p.elbow[i]);
                        require(dot(direction,p.hands[i].forward)>std::cos(radians(i ? 21 : 36)),
                                "The wrists follow both forearms through contact and release");
                    }
                }
                require(length(blade.at(SwordPose::extent)-previous.gear.sword.at(SwordPose::extent))*hz<6.,
                        "The tip follows a continuous path in both directions");
                previous=p;
            }
            require(leaving>hz/3 && returning>hz/3,"Both directions travel through the scabbard");
            require(phases[23]>phases[32] && phases[85]==1 && phases.back()==0,"Partial reversal and both endpoints");
            require(previous.handLift==1 && previous.hands[1].grip==0,"Selection 1 leaves the hands open");
            return phases;
        };
        const auto slow=exercise(30),fast=exercise(120);
        for(std::size_t i=0;i<slow.size();++i) near(slow[i],fast[i],1e-6,"The gesture follows elapsed time");
    });
    test("explorer_body","Held sword follows the wrist through breathing, gait and changes of pitch",[] {
        const BodySurface floor=[](Vec3 p){p.y=0;return p;};
        for(double degreesPitch:{-88.,-40.,0.,45.,88.}) {
            ExplorerGait gait;BodyFrame f{{0,Explorer::eyeHeight,0},{0,1,0},{0,0,-1}};
            f.lookPitch=radians(degreesPitch);f.hands=HandMode::Sword;
            const auto eye=Vec3{0,Explorer::eyeHeight,-headLean(f.lookPitch)};
            const auto look=rotate(f.forward,{1,0,0},f.lookPitch),up=cross({1,0,0},look);
            const auto start=gait.update(f,0,floor).gear.sword.at(SwordPose::extent);
            double movement=0,minSwing=1,maxSwing=-1;
            for(int k=0;k<240;++k) {
                if(k>=120) f.eye+=f.forward*((k<180 ? 2.5 : 8.)/60);
                const auto p=gait.update(f,1./60,floor);const auto& sword=p.gear.sword;
                const auto tip=sword.at(SwordPose::extent);
                const auto forearm=p.wrist[1]-p.elbow[1],upper=p.elbow[1]-p.shoulder[1];
                require(dot(normalized(forearm),p.hands[1].forward)>std::cos(radians(15)),"Neutral wrist during gait");
                require(upper.x>.045 && upper.x<.075 && forearm.z<-.18,"Elbow by the jacket with the wrist in front");
                const double bend=dot(normalized(forearm),normalized(upper));
                require(bend>std::cos(radians(85)) && bend<std::cos(radians(20)),"Elbow neither folded nor locked");
                require(p.wrist[0].y<1.04 && p.wrist[0].x<-.29 && p.hands[0].grip==0,
                        "The unused hand hangs by the hip at all viewing angles");
                if(k>=180) {
                    minSwing=std::min(minSwing,p.wrist[0].z);
                    maxSwing=std::max(maxSwing,p.wrist[0].z);
                }
                if(degreesPitch==0 && k<120) {
                    const auto project=[&](Vec3 v){return (v-eye)/dot(v-eye,look);};
                    const auto line=project(tip)-project(sword.origin);
                    const double tilt=std::atan2(line.x,line.y);
                    require(tilt>radians(21) && tilt<radians(33),"Held silhouette leans to the right");
                    require(sword.normal().x<-.4 && sword.normal().z>0,"Guard turned slightly to the left");
                }
                if(k<120) movement=std::max(movement,length(tip-start));
                const auto ray=tip-eye;const double half=dot(ray,look)*std::tan(radians(36));
                if(degreesPitch==0)
                    require(ray.x>.15*half && ray.x<1.55*half && std::abs(dot(ray,up))<half,"Clear forward view");
                if(degreesPitch==-88)
                    require(p.elbow[1].y<1.29 && p.wrist[1].z<-.26,"Looking down keeps the arm below and ahead of the chest");
                if(degreesPitch==88) require(p.wrist[1].y<1.82,"Looking at the sky leaves the hand below the head");
                near(dot(sword.axis,sword.across),0,1e-7,"Rigid prop frame");
                near(length(sword.normal()),1,1e-7,"No scaling as the wrist turns");
                near(length(p.wrist[1]-p.elbow[1]),.272,1e-7,"Constant forearm length while holding");
                near(length(p.elbow[1]-p.shoulder[1]),.305,1e-7,"Constant upper arm length while holding");
                near(length(p.wrist[0]-p.elbow[0]),.272,1e-7,"Constant forearm length on the free side");
                near(length(p.elbow[0]-p.shoulder[0]),.305,1e-7,"Constant upper arm length on the free side");
            }
            require(movement>.006 && movement<.10,"Subtle motion while standing still");
            require(maxSwing-minSwing>.20,"The relaxed arm swings with the stride");
        }
    });
    test("explorer_body","Looking past the held pose lets the head move independently",[] {
        const BodySurface floor=[](Vec3 p){p.y=0;return p;};
        for(double sign:{-1.,1.}) {
            ExplorerGait gait;BodyFrame f{{0,Explorer::eyeHeight,0},{0,1,0},{0,0,-1}};
            f.hands=HandMode::Sword;f.lookPitch=sign*radians(70);
            const auto start=gait.update(f,0,floor);
            f.lookPitch=sign*radians(88);
            auto prev=gait.update(f,.15,floor);
            require(length(start.wrist[1]-prev.wrist[1])<.01,"Neck takes over at extreme pitch");
            f.lookPitch=-f.lookPitch;f.forward=rotate(f.forward,f.up,radians(100));
            for(int k=0;k<120;++k) {
                const auto pose=gait.update(f,1./120,floor);
                require(length(pose.wrist[1]-prev.wrist[1])<.04,"No snap after a rapid turn");
                require(length(pose.wrist[0]-start.wrist[0])<.035,"Free hand ignores the gaze");
                prev=pose;
            }
            require(sign*(start.wrist[1].y-prev.wrist[1].y)>.45,"The held arm catches up smoothly");
        }
    });
    test("explorer_body","Mouse timing selects one gesture per press even between frames",[] {
        constexpr auto threshold=SwordActions::holdMilliseconds;
        for(unsigned duration:{0u,threshold-1,threshold,threshold+400}) {
            SwordActions actions;
            constexpr std::uint32_t start=0xffffff80u;
            actions.press(start);
            actions.release(start+duration);
            for(unsigned k=0;k<12;++k) {
                const auto m=actions.update(start+duration+50*k,.05);
                if(k==4) {
                    if(duration<threshold) require(m.slash>.95 && m.thrust==0,"Short press selects a sweep");
                    else require(m.thrust>.95 && m.slash==0,"Hold works without an intervening frame");
                }
                if(k==11) require(m.slash+m.follow+m.thrust+m.windup==0,"Return to rest");
            }
        }
        for(int hz:{30,60,120}) {
            SwordActions actions;
            actions.press(0);
            int pulses=0;double previous=0;
            for(int k=0;k<3*hz;++k) {
                const auto now=static_cast<std::uint32_t>(k*1000/hz);
                if(k==2*hz) actions.release(now);
                const auto m=actions.update(now,1./hz);
                if(now<threshold) require(m.thrust==0,"Hold threshold is real time");
                if(m.thrust>.9 && previous<=.9) ++pulses;
                previous=m.thrust;
                require(m.slash==0 && (k<hz || m.thrust==0),"No repeat or extra strike on release");
            }
            require(pulses==1,"Holding starts exactly one action before release");
        }
    });
    test("explorer_body","Block takes priority and cancels pending mouse gestures",[] {
        SwordActions actions;
        actions.press(0);actions.release(52);
        for(int k=1;k<=5;++k) actions.update(52+40*k,.04);
        const auto active=actions.update(262,.01);
        require(active.slash>.95,"Sweep in progress");
        actions.press(273);actions.release(315);
        actions.block(true);
        const auto first=actions.update(325,.01);
        require(first.slash>.90 && first.block>0,"Transition starts from the current arm pose");
        actions.press(340);
        for(unsigned k=1;k<=40;++k) {
            const auto m=actions.update(325+25*k,.025);
            if(k>=7) require(m.block==1 && m.slash+m.thrust==0,"Held block overrides both buttons");
        }
        actions.block(false);actions.release(1330);
        for(unsigned k=1;k<=40;++k) {
            const auto m=actions.update(1330+25*k,.025);
            require(m.slash+m.thrust==0 && (k<6 || m.block==0),"No queued strike after block");
        }
        actions.block(true);actions.block(false);
        require(actions.update(2400,.08).block>0,"A short secondary click is visible");
        actions.cancel();
        actions.press(2600);actions.update(2770,.1);actions.cancel();actions.release(3100);
        for(unsigned k=0;k<10;++k) {
            const auto m=actions.update(3100+50*k,.05);
            require(m.slash+m.thrust==0 && (k<3 || m.block+m.windup==0),"Cancellation clears held input");
        }
    });
    test("explorer_body","Animated arm keeps its proportions, contact and distinct screen paths",[] {
        const BodySurface floor=[](Vec3 p){p.y=0;return p;};
        for(double pitch:{-88.,-45.,0.,45.,88.}) for(double speed:{0.,2.5,8.}) {
            ExplorerGait gait;BodyFrame f{{0,Explorer::eyeHeight,0},{0,1,0},{0,0,-1}};
            f.hands=HandMode::Sword;f.lookPitch=radians(pitch);
            auto prev=gait.update(f,0,floor);
            SwordActions actions;
            for(unsigned k=0;k<360;++k) {
                const auto now=k*1000/120;
                if(k==0 || k==100) actions.press(now);
                if(k==7 || k==222) actions.release(now);
                if(k==240 || k==310) actions.block(k==240);
                f.swordMotion=actions.update(now,1./120);
                f.eye+=f.forward*(speed/120);
                const auto p=gait.update(f,1./120,floor);
                const auto& g=p.gear.sword;const auto& hand=p.hands[1];
                const auto fore=p.wrist[1]-p.elbow[1],upper=p.elbow[1]-p.shoulder[1];
                near(length(upper),.305,1e-7,"Upper arm length");
                near(length(fore),.272,1e-7,"Forearm length");
                require(dot(normalized(fore),normalized(upper))<std::cos(radians(12)),"Elbow keeps a bend");
                require(dot(normalized(fore),hand.forward)>std::cos(radians(32)),"Limited wrist tilt");
                require(p.wrist[0].y<1.04 && p.hands[0].grip==0,"Free arm remains relaxed");
                const auto palm=p.wrist[1]+hand.forward*.073-hand.dorsal*.032;
                near(length(palm-g.at(-SwordPose::handleOffset)),0,1e-6,"Rigid contact through a gesture");
                near(length(g.normal()),1,1e-7,"Stable prop basis");
                const auto tip=g.at(SwordPose::extent);
                require(length(tip-prev.gear.sword.at(SwordPose::extent))<.14,"No one-frame jumps");
                if(pitch==0 && speed==0) {
                    if(k==34) require(tip.x<-.38 && tip.y<1.75,"Sweep crosses the view");
                    if(k==157) require(tip.z<-.94 && std::abs(tip.x)<.09,"Forward foreshortening");
                    if(k==290) require(tip.x<-.20 && tip.y>1.82 && g.origin.x>.08,"Diagonal block");
                }
                prev=p;
            }
        }
    });
    test("explorer_body","Costume meshes follow stowing, immersion and flight",[] {
        const BodySurface floor=[](Vec3 p){p.y=0;return p;};
        ExplorerGait gait;BodyFrame f{{0,Explorer::eyeHeight,0},{0,1,0},{0,0,-1}};
        std::vector<BodyFace> mesh;
        const auto sample=[&] {
            ExplorerPose p;
            for(int k=0;k<135;++k) p=gait.update(f,1./60,floor);
            makeExplorerMesh(p,mesh);
            bool metal=false;
            for(const auto& face:mesh) {
                if(face.material==BodyMaterial::Bronze) metal=true;
                else require(!metal,"Bronze is the last drawing batch");
                if(face.material==BodyMaterial::Ordinary) continue;
                const auto& v=face.vertices;
                require(dot(cross(v[1].point-v[0].point,v[2].point-v[0].point),v[0].normal)>1e-11,
                        "Prop normals and triangle winding agree");
            }
            require(metal==p.visible,"Equipment follows body visibility");
            return p;
        };
        const auto start=sample();const auto seated=mesh.size();
        f.hands=HandMode::Sword;const auto active=sample();
        require(active.gear.phase==1 && mesh.size()>seated,"Blade emerges from the visible scabbard");
        f.hands=HandMode::Lowered;const auto down=sample();
        near(length(down.gear.sword.origin-start.gear.sword.origin),0,1e-6,"The sword returns to the belt");
        require(mesh.size()==seated && down.handLift==0,"Lowering frees the view");
        f.hands=HandMode::Sword;sample();
        f.swimming=true;f.grounded=false;f.swimDrive=f.forward*1.6;
        const auto swimmer=sample();
        require(swimmer.gear.phase==0 && swimmer.hands[1].grip==0 && swimmer.crawl>.95,"Swimming frees both hands");
        f.flying=true;sample();require(mesh.empty(),"No floating equipment in flight");
    });
    test("explorer_body","Swimming and flight take priority over the raised pose",[] {
        const BodySurface floor=[](Vec3 p){p.y=0;return p;};
        ExplorerGait gait;BodyFrame f{{0,Explorer::eyeHeight,0},{0,1,0},{0,0,-1}};
        f.hands=HandMode::Empty;ExplorerPose p;
        for(int k=0;k<90;++k) p=gait.update(f,1./60,floor);
        f.swimming=true;f.grounded=false;f.swimDrive=f.forward*1.6;
        for(int k=0;k<150;++k) p=gait.update(f,1./60,floor);
        require(p.handLift==0 && p.crawl>.95,"Hands return to the stroke in deep water");
        f.swimming=false;f.flying=true;
        require(!gait.update(f,1./60,floor).visible,"Flight suppresses raised hands");
        f.flying=false;f.grounded=true;f.hands=HandMode::Lowered;
        p=gait.update(f,1./60,floor);
        require(p.handLift==0 && p.visible && p.wrist[0].y<1.1,"Landing starts with relaxed arms");
    });
    test("explorer_body","Sculling and alternating kicks continue under an idle drifting swimmer",[] {
        const Vec3 up{0,1,0},look{0,0,-1};BodyFrame f{{0,1.75,0},up,look,false,true};
        const BodySurface noFloor=[](Vec3)->BodyContact{throw std::runtime_error("Swimming queried ground");};
        ExplorerGait gait;auto last=gait.update(f,0,noFloor);
        double hands[2]{},feet[2]{},minSweep=1,maxSweep=-1;int kickSigns=0;double before=0;
        for(int k=0;k<150;++k) {
            f.eye+=Vec3{.022,0,0};const auto p=gait.update(f,1./60,noFloor);
            near(p.crawl,0,0,"Passive current keeps a vertical tread");
            require(p.torsoUp.y>.97,"The torso stays upright when treading");
            for(int j=0;j<2;++j) {
                const auto& b=p.boots[j];require(!b.planted && b.sole.y<p.pelvis.y-.48,"Kicks stay beneath the body");
                require(p.wrist[j].y<1.38,"Sculling hands stay below the surface at the resting eye height");
                hands[j]+=length(p.wrist[j]-last.wrist[j]);feet[j]+=length(b.sole-last.boots[j].sole);
                const double spread=(j ? 1. : -1.)*(p.wrist[j].x-p.shoulder[j].x);
                minSweep=std::min(minSweep,spread);maxSweep=std::max(maxSweep,spread);
            }
            const double diff=p.boots[0].sole.z-p.boots[1].sole.z;
            if(diff*before<0) ++kickSigns;
            before=diff;last=p;
        }
        require(hands[0]>.8 && hands[1]>.8 && feet[0]>.65 && feet[1]>.65 && maxSweep-minSweep>.23 && kickSigns>=2,"Both hands scull and both legs circle");
    });
    test("explorer_body","Crawl alternates extended arms, recovery above the shoulder and flutter kicks",[] {
        const Vec3 up{0,1,0},look{0,0,-1};
        const BodySurface noFloor=[](Vec3)->BodyContact{throw std::runtime_error("Swimming queried ground");};
        BodyFrame f{{0,1.75,0},up,look,false,true};ExplorerGait gait;
        auto last=gait.update(f,0,noFloor);f.swimDrive=look*1.6;
        int leads[2]{},recovery[2]{},kicks=0;double before=0;
        for(int k=0;k<300;++k) {
            f.eye+=look*(1.6/60.);const auto p=gait.update(f,1./60,noFloor);
            require(std::abs(p.crawl-last.crawl)<.07,"Stroke blends in without a mode snap");
            for(int j=0;j<2;++j) {
                near(length(p.knee[j]-p.hip[j]),.46,1e-7,"Swimming thigh length");
                near(length(p.ankle[j]-p.knee[j]),.445,1e-7,"Swimming shin length");
                near(length(p.wrist[j]-p.elbow[j]),.272,1e-7,"Underwater forearm length");
                near(length(p.elbow[j]-p.shoulder[j]),.305,1e-7,"Underwater upper arm length");
                require(length(p.wrist[j]-last.wrist[j])<.13,"No wrist jumps between stroke segments");
                if(k<100) continue;
                require(p.torsoUp.z<-.95 && !p.boots[j].planted,"Crawl has a prone body and free feet");
                if(p.wrist[j].z<p.shoulder[j].z-.35 && p.wrist[1-j].z>p.shoulder[1-j].z+.16) ++leads[j];
                if(p.elbow[j].y>p.shoulder[j].y+.12 && p.shoulder[j].y>p.shoulder[1-j].y+.07) ++recovery[j];
            }
            const double diff=p.ankle[0].y-p.ankle[1].y;
            if(k>100 && diff*before<0) ++kicks;
            before=diff;last=p;
        }
        require(leads[0]>5 && leads[1]>5 && recovery[0]>5 && recovery[1]>5 && kicks>8,"Each recovery raises its shoulder and elbow opposite the pulling arm, while the legs flutter");
        f.swimDrive={};for(int k=0;k<130;++k) last=gait.update(f,1./60,noFloor);
        require(last.crawl<.002 && last.torsoUp.y>.97,"Gliding returns smoothly to treading");
    });
    test("explorer_body","River drift and player propulsion are distinct in live navigation",[] {
        World world;const auto site=world.waterNetwork()->find(RiverKind::Major,world.findLand());
        Simulation sim(world,site.center,0,0);Explorer explorer(world);
        explorer.teleport(world,site.center,&sim.water);
        const auto start=explorer.up();
        for(int k=0;k<35;++k) explorer.update(world,{},.1,&sim.water,&sim.motion);
        require(explorer.swimming() && length(explorer.up()-start)*world.config().radius>.05,"River carries the swimmer");
        near(length(explorer.swimDrive()),0,0,"Drift alone applies no stroke");
        explorer.update(world,{1,0,0,false,false},.1,&sim.water,&sim.motion);
        require(dot(explorer.swimDrive(),explorer.horizontalForward())>1.5,"Forward input drives a crawl");
        explorer.update(world,{0,0,-1,false,false},.1,&sim.water,&sim.motion);
        require(dot(explorer.swimDrive(),explorer.up())< -1.5,"Dive input drives a downward stroke");
        explorer.update(world,{},.1,&sim.water,&sim.motion);
        near(length(explorer.swimDrive()),0,0,"Coasting clears intentional propulsion");
    });
    test("explorer_body","Turning, diving, frame rate and water exits preserve a coherent swimmer",[] {
        const Vec3 up{0,1,0},look{0,0,-1};
        const BodySurface floor=[](Vec3 p){p.y=0;return p;};
        BodyFrame f{{0,1.75,0},up,look,false,true};
        const auto atRate=[&](int hz) {
            ExplorerGait gait;gait.update(f,0,floor);BodyFrame drive=f;
            drive.swimDrive=normalized(Vec3{1,-.65,0})*2.6;ExplorerPose p;
            for(int k=0;k<hz*2;++k) p=gait.update(drive,1./hz,floor);
            require(dot(p.forward,Vec3{1,0,0})>.99 && p.torsoUp.y<-.25,"Stroke follows sideways travel and dive pitch");
            std::vector<BodyFace> mesh;makeExplorerMesh(p,mesh);
            for(const auto& face:mesh) for(const auto& v:face.vertices) {
                near(length(v.normal),1,1e-7,"Finite posed normal");require(length(v.point)<3.3,"Attached garment stays near the body");
            }
            drive.swimming=false;drive.grounded=true;
            const auto landed=gait.update(drive,1./hz,floor);
            for(const auto& b:landed.boots) {require(b.planted,"Shore replant");near(soleClearance(landed,b,floor),0,1e-8,"Exact ground contact on exit");}
            drive.flying=true;require(!gait.update(drive,1./hz,floor).visible,"Flight hides swimming geometry");
            drive.flying=false;drive.swimming=true;drive.grounded=false;drive.swimDrive={};
            near(gait.update(drive,0,floor).crawl,0,0,"A new water entry forgets the old stroke");
            return p;
        };
        const auto a=atRate(30),b=atRate(120);
        for(int j=0;j<2;++j) {
            near(length(a.wrist[j]-b.wrist[j]),0,1e-6,"Wrist paths agree at both frame rates");
            near(length(a.ankle[j]-b.ankle[j]),0,1e-6,"Kick paths agree at both frame rates");
        }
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
