#include "planet/renderer.hpp"
#include "planet/karst.hpp"
#include <chrono>
#include <array>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <vector>
#include <cstring>
#include <cstdlib>
#include <cstddef>

namespace planet {
namespace {
struct DrawTimer {
    double& milliseconds;
    std::chrono::steady_clock::time_point start=std::chrono::steady_clock::now();
    ~DrawTimer() { milliseconds+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count(); }
};
}
namespace {
// Looking down brings the eyes forward of the shoulders. Keep the foot
// anchors on the navigation capsule as the head leans within its radius.
Vec3 surfaceEye(const Explorer& explorer,double radius) {
    const double lean=explorer.flying ? 0 : explorer.swimming() ?
        .065*smoothstep(radians(25),radians(82),-explorer.pitch()) : headLean(explorer.pitch());
    return explorer.up()*(radius+explorer.altitude()+explorer.stepViewOffset())+explorer.horizontalForward()*lean;
}
double surfaceNearPlane(const Explorer& explorer,bool submerged,const ViewState& view) {
    if(submerged || explorer.swimming() || explorer.underground()) return .08;
    if(explorer.flying) return .25;
    // A close sleeve can cross the usual near plane even at level pitch.
    // Keep the projection stable throughout the gesture and its recovery.
    const auto& m=view.swordMotion;
    if(view.hands==HandMode::Sword || m.block>0 || m.slash>0 || m.thrust>0) return .08;
    // The sleeves pass close to the eye when reaching overhead.
    const double pitch=explorer.pitch();
    return mix(.25,.075,pitch>0 ? smoothstep(0,radians(35),pitch) :
                                  smoothstep(radians(34),radians(69),-pitch));
}
void perspective(double fov,double aspect,double nearPlane,double farPlane) {
    const double top = nearPlane*std::tan(fov/2);
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    glFrustum(-top*aspect,top*aspect,-top,top,nearPlane,farPlane);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
}
void camera(Vec3 eye,Vec3 forward,Vec3 up) {
    const Vec3 f=normalized(forward), side=normalized(cross(f,up)), u=cross(side,f);
    const GLdouble matrix[]{side.x,u.x,-f.x,0,side.y,u.y,-f.y,0,side.z,u.z,-f.z,0,0,0,0,1};
    glMultMatrixd(matrix); glTranslated(-eye.x,-eye.y,-eye.z);
}
void rect(float x,float y,float w,float h,Color c,float alpha=1) {
    glColor4f(c.r,c.g,c.b,alpha);
    glBegin(GL_QUADS);
    glVertex2f(x,y); glVertex2f(x+w,y); glVertex2f(x+w,y+h); glVertex2f(x,y+h);
    glEnd();
}
std::string fixed(double value,int precision=1) {
    std::ostringstream out; out << std::fixed << std::setprecision(precision) << value; return out.str();
}
GLuint makeFont(HDC dc,int size,int weight,int* widths=nullptr) {
    const HFONT font = CreateFontW(size,0,0,0,weight,FALSE,FALSE,FALSE,ANSI_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,FF_DONTCARE,L"Consolas");
    if (!font) throw std::runtime_error("Cannot create HUD font");
    const auto previous = SelectObject(dc,font);
    if(widths && !GetCharWidth32W(dc,32,127,widths)) std::fill_n(widths,96,8);
    const GLuint base=glGenLists(96);
    const bool ok=base!=0 && wglUseFontBitmapsW(dc,32,96,base);
    SelectObject(dc,previous); DeleteObject(font);
    if (!ok) { if (base) glDeleteLists(base,96); throw std::runtime_error("Cannot create OpenGL font"); }
    return base;
}
GLuint makeTreeTexture(TreeSpriteRegions& regions) {
    GLuint texture=0;
    glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    auto texels=makeTreeAtlas();
    for(int y=0;y<treeTileSize*treeAtlasTiles;++y) for(int x=0;x<treeTileSize*treeAtlasTiles;++x) {
        if(!texels[static_cast<std::size_t>(y*treeTileSize*treeAtlasTiles+x)][3]) continue;
        auto& b=regions[static_cast<std::size_t>((y/treeTileSize)*treeAtlasTiles+x/treeTileSize)];
        const double u=static_cast<double>(x%treeTileSize)/treeTileSize,v=static_cast<double>(y%treeTileSize)/treeTileSize;
        b.left=std::min(b.left,u);b.right=std::max(b.right,u+1./treeTileSize);
        b.bottom=std::min(b.bottom,v);b.top=std::max(b.top,v+1./treeTileSize);
    }
    for(int size=treeTileSize*treeAtlasTiles,level=0;size>=1;size/=2,++level) {
        glTexImage2D(GL_TEXTURE_2D,level,GL_RGBA,size,size,0,GL_RGBA,GL_UNSIGNED_BYTE,texels.data());
        if(size==1) break;
        std::vector<LeafPixel> mip(static_cast<std::size_t>(size*size/4));
        for(int y=0;y<size/2;++y) for(int x=0;x<size/2;++x) {
            std::array<unsigned,4> sum{};
            for(int j=0;j<2;++j) for(int i=0;i<2;++i) {
                const auto c=texels[static_cast<std::size_t>((2*y+j)*size+2*x+i)];
                for(int k=0;k<3;++k) sum[k]+=c[k]*c[3];
                sum[3]+=c[3];
            }
            auto& value=mip[static_cast<std::size_t>(y*size/2+x)];
            for(int k=0;k<3;++k) value[k]=static_cast<unsigned char>(sum[k]/std::max(1U,sum[3]));
            value[3]=static_cast<unsigned char>((sum[3]+2)/4);
        }
        texels=std::move(mip);
    }
    return texture;
}
void emitTerrainBatch(const TerrainMaterials& materials,const TerrainMesh& mesh,std::size_t part) {
    const auto& batch=mesh.batches[part];
    for(auto i=batch.first;i<batch.first+batch.count;++i) {
        const auto first=mesh.drawOrder[i];
        for(unsigned j=0;j<3;++j) materials.vertex(mesh.terrain[first+j]);
    }
}

}
Renderer::Renderer(HDC dc,bool proceduralMaterials,bool grassShaders,bool foliageShaders) {
    materials_.initialize(proceduralMaterials);
    waterEffects_.initialize(proceduralMaterials);
    grassPainter_.initialize(grassShaders);
    foliagePainter_.initialize(foliageShaders);
    font_=makeFont(dc,15,FW_NORMAL,fontWidths_.data()); headingFont_=makeFont(dc,28,FW_BOLD);
    terrainGrid_=glGenLists(1); globe_=glGenLists(1); caves_=glGenLists(1);weatherMap_=glGenLists(1);shadows_=glGenLists(1);
    waterMap_=glGenLists(1);grass_=glGenLists(1);
    if (!terrainGrid_ || !globe_ || !caves_ || !weatherMap_ || !shadows_ || !waterMap_ || !grass_) throw std::runtime_error("Cannot allocate terrain display lists");
    glGetIntegerv(GL_STENCIL_BITS,&stencilBits_);
    glPixelStorei(GL_UNPACK_ALIGNMENT,1);
    treeAtlas_=makeTreeTexture(treeRegions_);
    glGenTextures(1,&riverTexture_);glBindTexture(GL_TEXTURE_2D,riverTexture_);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    std::vector<unsigned char> ripples(128*128);
    for(int y=0;y<128;++y) for(int x=0;x<128;++x) ripples[static_cast<std::size_t>(y*128+x)]=static_cast<unsigned char>(215+24*std::cos(tau*x/32+1.5*std::sin(tau*y/64))+12*randomUnit(static_cast<std::uint64_t>(y*128+x)));
    for(int size=128,level=0;;size/=2,++level) {
        glTexImage2D(GL_TEXTURE_2D,level,GL_LUMINANCE,size,size,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,ripples.data());
        if(size==1) break;
        std::vector<unsigned char> next(static_cast<std::size_t>(size*size/4));
        for(int y=0;y<size/2;++y) for(int x=0;x<size/2;++x) next[static_cast<std::size_t>(y*(size/2)+x)]=static_cast<unsigned char>((ripples[static_cast<std::size_t>(2*y*size+2*x)]+ripples[static_cast<std::size_t>(2*y*size+2*x+1)]+ripples[static_cast<std::size_t>((2*y+1)*size+2*x)]+ripples[static_cast<std::size_t>((2*y+1)*size+2*x+1)])/4);
        ripples=std::move(next);
    }
    const auto* extensions=reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
    const auto* version=reinterpret_cast<const char*>(glGetString(GL_VERSION));
    stencilWrap_=(version && std::atof(version)>=1.4) || (extensions && std::strstr(extensions,"GL_EXT_stencil_wrap"));
    if(version && std::atof(version)>=2.) {
        const auto proc=wglGetProcAddress("glStencilOpSeparate");
        const auto address=reinterpret_cast<std::uintptr_t>(proc);
        static_assert(sizeof(stencilOpSeparate_)==sizeof(proc));
        if(address>3 && address!=~std::uintptr_t{}) std::memcpy(&stencilOpSeparate_,&proc,sizeof(proc));
    }
    glEnable(GL_DEPTH_TEST); glEnable(GL_NORMALIZE);
    glEnable(GL_COLOR_MATERIAL); glColorMaterial(GL_FRONT_AND_BACK,GL_AMBIENT_AND_DIFFUSE);
    glEnable(GL_LIGHT0);
    const GLfloat ambient[]{0.3f,0.3f,0.3f,1}; glLightModelfv(GL_LIGHT_MODEL_AMBIENT,ambient);
    // A tiny generated material gives a visual metre scale without external assets.
    glGenTextures(1,&detailTexture_); glBindTexture(GL_TEXTURE_2D,detailTexture_);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    std::vector<unsigned char> pixels(128*128);
    for(std::size_t i=0;i<pixels.size();++i)
        pixels[i]=static_cast<unsigned char>(183+72*randomUnit(i+2718));
    int size=128,level=0;
    glPixelStorei(GL_UNPACK_ALIGNMENT,1);
    while(true) {
        glTexImage2D(GL_TEXTURE_2D,level,GL_LUMINANCE,size,size,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,pixels.data());
        if(size==1) break;
        std::vector<unsigned char> next(static_cast<std::size_t>(size*size/4));
        for(int y=0;y<size/2;++y) for(int x=0;x<size/2;++x) {
            const auto index=static_cast<std::size_t>(2*y*size+2*x);
            next[static_cast<std::size_t>(y*(size/2)+x)]=static_cast<unsigned char>((pixels[index]+pixels[index+1]+pixels[index+size]+pixels[index+size+1])/4);
        }
        pixels=std::move(next); size/=2; ++level;
    }
    // A generated, soft density footprint; cloud water and motion come from Weather.
    glGenTextures(1,&cloudTexture_); glBindTexture(GL_TEXTURE_2D,cloudTexture_);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    std::vector<unsigned char> cloudPixels(64*64*4);
    const Noise cloudNoise(7117);
    for(int y=0;y<64;++y) for(int x=0;x<64;++x) {
        const double px=(x+0.5)/32-1,py=(y+0.5)/32-1;
        const double radius=std::hypot(px,py)+0.10*cloudNoise.fbm({px*4,py*4,0.5},3);
        const double density=(1-smoothstep(0.40,0.98,radius))*std::exp(-0.5*radius*radius);
        const auto i=static_cast<std::size_t>((y*64+x)*4);
        const auto shade=static_cast<unsigned char>(205+50*(y/63.0));
        cloudPixels[i]=shade; cloudPixels[i+1]=shade; cloudPixels[i+2]=shade;
        cloudPixels[i+3]=static_cast<unsigned char>(255*clamp(density,0.0,1.0));
    }
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,64,64,0,GL_RGBA,GL_UNSIGNED_BYTE,cloudPixels.data());
    initPrecipitationTexture();
}
Renderer::~Renderer() {
    discardSunUpload();if(sunChunks_) glDeleteLists(sunChunks_,sunChunksCount_);
    discardUpload();if(terrainChunks_) glDeleteLists(terrainChunks_,terrainChunksCount_);
    glDeleteLists(globe_,1);if(geologyGlobe_) glDeleteLists(geologyGlobe_,1);
    glDeleteLists(terrainGrid_,1);
    if(localPlantLists_) glDeleteLists(localPlantLists_,localPlantListCount_);
    glDeleteLists(caves_,1);glDeleteLists(grass_,1);
    glDeleteLists(weatherMap_,1);
    glDeleteLists(shadows_,1);
    glDeleteLists(waterMap_,1);if(majorRiverMap_) glDeleteLists(majorRiverMap_,1);
    glDeleteTextures(1,&riverTexture_);
    glDeleteLists(font_,96); glDeleteLists(headingFont_,96);
    glDeleteTextures(1,&detailTexture_);
    glDeleteTextures(1,&treeAtlas_);glDeleteTextures(1,&cloudTexture_);
    glDeleteTextures(1,&precipitationTexture_);
}
std::string Renderer::device() const {
    const auto* vendor=glGetString(GL_RENDERER);
    return vendor ? reinterpret_cast<const char*>(vendor) : "unknown";
}
void Renderer::buildTerrain(const World& world,const Explorer& explorer,const Hydrology& water,double seconds,const Flora& flora) {
    DrawTimer timer{timings_.terrain};
    uploadTerrain(makeTerrainMesh(world,water,explorer.up(),explorer.altitude(),seconds,2,&flora));
}
void Renderer::uploadTerrain(TerrainMesh mesh) {
    discardUpload();
    const auto compile=[&](GLuint list,const std::vector<TerrainVertex>& vertices) {
        glNewList(list,GL_COMPILE);glBegin(GL_TRIANGLES);
        for(const auto& v:vertices) {
            materials_.vertex(v);
        }
        glEnd();glEndList();
    };
    if(terrainChunks_) glDeleteLists(terrainChunks_,terrainChunksCount_);
    terrainChunksCount_=static_cast<GLsizei>(mesh.batches.size());
    terrainChunks_=glGenLists(terrainChunksCount_);
    if(terrainChunksCount_ && !terrainChunks_) throw std::runtime_error("Cannot allocate terrain batches");
    for(std::size_t i=0;i<mesh.batches.size();++i) {
        glNewList(terrainChunks_+static_cast<GLuint>(i),GL_COMPILE);glBegin(GL_TRIANGLES);
        emitTerrainBatch(materials_,mesh,i);glEnd();glEndList();
    }
    compile(caves_,mesh.caves);
    glNewList(terrainGrid_,GL_COMPILE);glBegin(GL_LINES);
    for(const auto& v:mesh.grid) {glColor4f(.20f,.82f,1.f,v.alpha);glVertex3d(v.position.x,v.position.y,v.position.z);}
    glEnd();glEndList();glNewList(shadows_,GL_COMPILE);glEndList();
    adoptTerrain(std::move(mesh));
}
void Renderer::adoptTerrain(TerrainMesh mesh) {
    terrainPicks_=std::move(mesh.picks);
    treeViewWidth_=0;treeCatalogue_=std::move(mesh.treeCatalogue);terrainBatches_=std::move(mesh.batches);
    horizonTriangles_=mesh.horizonTriangles;treeCards_=std::move(mesh.treeCards);
    footing_=std::move(mesh.footing);
    canopy_=std::move(mesh.canopy);canopyYoung_=mesh.youngFlora;canopyAge_=mesh.canopyAge;canopySites_=mesh.canopySites;
    anchor_=mesh.anchor;east_=mesh.east;north_=mesh.north;terrainStep_=mesh.spacing;terrainEyeHeight_=mesh.eyeHeight;
    waterRevision_=mesh.waterRevision;waterSteps_=mesh.waterSteps;snowRevision_=mesh.snowRevision;lastTerrainTime_=mesh.seconds;
    terrainCasters_=std::move(mesh.casters);waterVertices_=std::move(mesh.waterVertices);waterTriangles_=std::move(mesh.waterTriangles);
    waterSurface_.invalidate();
    objectSites_=std::move(mesh.plants);riverSegments_=std::move(mesh.rivers);riverStrips_=std::move(mesh.riverStrips);caveCount_=mesh.caves.size()/3;
    grassRoots_=std::move(mesh.grass);grassGroundDirty_=true;
    lastFloraDay_=-1e30;shadowDirty_=true;dirty_=false;
}
void Renderer::discardUpload() {
    if(!meshUpload_) return;
    std::size_t count=0;for(auto n:meshUpload_->chunks) count+=n;
    if(meshUpload_->lists) glDeleteLists(meshUpload_->lists,static_cast<GLsizei>(count));
    meshUpload_.reset();
}
void Renderer::beginUpload(SceneMesh scene) {
    discardUpload();MeshUpload upload;upload.scene=std::move(scene);upload.epoch=terrainEpoch_;
    constexpr std::size_t chunk=3072;
    const auto& mesh=upload.scene.terrain;
    const std::array sizes{mesh.terrain.size(),mesh.caves.size(),mesh.grid.size(),upload.scene.shadows.size()*3,upload.scene.plants.vertices.size(),upload.scene.grass.vertices.size(),upload.scene.plants.moving.size(),upload.scene.plants.stones.size()};
    std::size_t count=0;
    for(std::size_t i=0;i<sizes.size();++i) {
        const auto block=i==4 || i>=6 ? foliageBatchVertices : chunk;
        upload.chunks[i]=i==0 ? mesh.batches.size() : (sizes[i]+block-1)/block;count+=upload.chunks[i];
    }
    upload.lists=glGenLists(static_cast<GLsizei>(count));
    if(!upload.lists) throw std::runtime_error("Cannot allocate streamed terrain display lists");
    meshUpload_=std::move(upload);
}
void Renderer::advanceUpload(const Flora& flora) {
    if(!meshUpload_) return;
    if(meshUpload_->epoch!=terrainEpoch_) {discardUpload();++terrainDiscarded_;return;}
    DrawTimer timer{timings_.terrain};const auto start=std::chrono::steady_clock::now();
    auto& upload=*meshUpload_;auto& scene=upload.scene;auto& mesh=scene.terrain;
    std::size_t count=0;for(auto n:upload.chunks) count+=n;
    constexpr std::size_t chunk=3072;
    // Each list is closed before drawing a frame. Never expose a partially
    // uploaded mesh, and budget driver work independently of CPU generation.
    do {
        std::size_t section=0,part=upload.next;
        while(section+1<upload.chunks.size() && part>=upload.chunks[section]) part-=upload.chunks[section++];
        const auto block=section==4 || section>=6 ? foliageBatchVertices : chunk;
        const auto first=part*block;
        glNewList(upload.lists+static_cast<GLuint>(upload.next),GL_COMPILE);glBegin(section==2 ? GL_LINES : GL_TRIANGLES);
        if(section==0) emitTerrainBatch(materials_,mesh,part);
        else if(section==1) {
            const auto& vertices=mesh.caves;
            for(std::size_t i=first;i<std::min(first+chunk,vertices.size());++i) {const auto& v=vertices[i];
                materials_.vertex(v);
            }
        } else if(section==4) {
            for(std::size_t i=first;i<std::min(first+block,scene.plants.vertices.size());++i)
                foliagePainter_.vertex(scene.plants.vertices[i],false);
        } else if(section==7) {
            for(std::size_t i=first;i<std::min(first+block,scene.plants.stones.size());++i) foliagePainter_.stoneVertex(scene.plants.stones[i]);
        } else if(section==6) {
            for(std::size_t i=first;i<std::min(first+block,scene.plants.moving.size());++i) foliagePainter_.vertex(scene.plants.moving[i]);
        } else if(section==2) {
            for(std::size_t i=first;i<std::min(first+chunk,mesh.grid.size());++i) {const auto& v=mesh.grid[i];
                glColor4f(.20f,.82f,1.f,v.alpha);glVertex3d(v.position.x,v.position.y,v.position.z);
            }
        } else if(section==5) {
            for(std::size_t i=first;i<std::min(first+chunk,scene.grass.vertices.size());++i) grassPainter_.vertex(scene.grass.vertices[i]);
        } else for(std::size_t i=first;i<std::min(first+chunk,scene.shadows.size()*3);++i) {
            const auto& t=scene.shadows[i/3];const auto p=i%3==0 ? t.a : i%3==1 ? t.b : t.c;glVertex3d(p.x,p.y,p.z);
        }
        glEnd();glEndList();++upload.next;
    } while(upload.next<count && std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()<3);
    if(upload.next<count) return;
    const std::array<GLuint,8> parents{0,caves_,terrainGrid_,shadows_,0,grass_,0,0};
    std::array<GLuint,8> firstList{};std::size_t offset=0;
    for(std::size_t section=0;section<parents.size();++section) {
        firstList[section]=upload.lists+static_cast<GLuint>(offset);
        if(parents[section]) {
            glNewList(parents[section],GL_COMPILE);
            for(std::size_t i=0;i<upload.chunks[section];++i) glCallList(firstList[section]+static_cast<GLuint>(i));
            glEndList();
        }
        offset+=upload.chunks[section];
    }
    if(terrainChunks_) glDeleteLists(terrainChunks_,terrainChunksCount_);
    terrainChunks_=upload.lists;terrainChunksCount_=static_cast<GLsizei>(count);upload.lists=0;
    const bool sameFlora=std::abs(flora.days()-scene.flora.days())<.25 &&
        std::abs(flora.calendarDay()-scene.flora.calendarDay())<.25 && flora.young()==scene.flora.young();
    shadowSun_=scene.sun;shadowCount_=scene.shadows.size();
    // A changed sun direction can be refreshed asynchronously after adopting
    // geometrically matching shadows. Never stall adoption for the solar clock.
    const bool validShadow=sameFlora && scene.hasShadows;
    if(localPlantLists_) glDeleteLists(localPlantLists_,localPlantListCount_);
    localPlantLists_=0;localPlantListCount_=0;
    adoptTerrain(std::move(mesh));adoptObjects(std::move(scene.plants),scene.flora,firstList[4],firstList[6],firstList[7]);shadowDirty_=!validShadow;
    grassPainter_.adopt(std::move(scene.grass));
    meshUpload_.reset();++terrainUploads_;
}
void Renderer::buildObjects(const World& world,const Flora& flora) {
    DrawTimer timer{timings_.plants};
    auto mesh=makePlantMesh(objectSites_,anchor_,east_,north_,world.config().radius,flora);
    const auto count=static_cast<GLsizei>(mesh.staticBatches.size()+mesh.movingBatches.size()+mesh.stoneBatches.size());
    const auto lists=count ? glGenLists(count) : 0;
    if(count && !lists) throw std::runtime_error("Cannot allocate plant display lists");
    GLuint next=lists;
    const auto compile=[&](const auto& vertices,auto emit) {
        for(std::size_t i=0;i<vertices.size();i+=foliageBatchVertices) {
            glNewList(next++,GL_COMPILE);glBegin(GL_TRIANGLES);
            for(std::size_t j=i;j<std::min(vertices.size(),i+foliageBatchVertices);++j) emit(vertices[j]);
            glEnd();glEndList();
        }
    };
    compile(mesh.vertices,[&](const auto& v){foliagePainter_.vertex(v,false);});
    const auto movingFirst=next;compile(mesh.moving,[&](const auto& v){foliagePainter_.vertex(v);});
    const auto stoneFirst=next;compile(mesh.stones,[&](const auto& v){foliagePainter_.stoneVertex(v);});
    if(localPlantLists_) glDeleteLists(localPlantLists_,localPlantListCount_);
    localPlantLists_=lists;localPlantListCount_=count;
    adoptObjects(std::move(mesh),flora,lists,movingFirst,stoneFirst);
    auto grass=makeGrassMesh(grassRoots_,anchor_,world.config().radius,flora);
    glNewList(grass_,GL_COMPILE);glBegin(GL_TRIANGLES);
    for(const auto& v:grass.vertices) grassPainter_.vertex(v);
    glEnd();glEndList();grassPainter_.adopt(std::move(grass));
}
void Renderer::adoptObjects(PlantMesh mesh,const Flora& flora,GLuint staticFirst,GLuint movingFirst,GLuint stoneFirst) {
    objectPicks_=std::move(mesh.picks);
    foliageField_.synchronize(mesh.foliage);
    foliagePainter_.adopt(mesh,staticFirst,movingFirst,stoneFirst);
    ++shadowRevision_;discardSunUpload();
    if(sunChunks_) glDeleteLists(sunChunks_,sunChunksCount_);
    sunChunks_=0;sunChunksCount_=0;
    objectCasters_=std::move(mesh.casters);shadowDirty_=true;focusPlant_=mesh.focus;
    detailCount_=mesh.objects;plantCount_=mesh.plants;marineCount_=mesh.marine;freshwaterCount_=mesh.freshwater;
    plantHeightSum_=mesh.heightSum;plantSpeciesCount_=mesh.species;
    floweringCount_=mesh.flowering;buddingCount_=mesh.budding;seedHeadCount_=mesh.seedHeads;
    treeCount_=mesh.trees;lianaHosts_=mesh.lianaHosts;maximumPlantHeight_=mesh.maximumHeight;
    lastFloraDay_=flora.days();lastFloraCalendar_=flora.calendarDay();lastYoung_=flora.young();
}
void Renderer::buildGlobe(const World& world,double seconds) {
    constexpr int latitudes=100,longitudes=200;
    const auto atlas=world.modules().enabled(Module::Rivers) ? world.waterNetwork() : nullptr;
    if(atlas && majorRiverAtlas_!=atlas) {
        if(!majorRiverMap_) majorRiverMap_=glGenLists(1);
        const auto lines=atlas->mapLines(true);mappedMajorRivers_=lines.size();
        glNewList(majorRiverMap_,GL_COMPILE);glPushAttrib(GL_LINE_BIT|GL_CURRENT_BIT);
        for(const auto& line:lines) {
            glLineWidth(line.discharge>=5000 ? 2.4f : line.discharge>=1800 ? 1.6f : 1.f);
            glColor3f(.09f,.53f,.73f);glBegin(GL_LINE_STRIP);
            for(const auto p:line.points) {const auto v=p*1.0015;glNormal3d(p.x,p.y,p.z);glVertex3d(v.x,v.y,v.z);}
            glEnd();
        }
        glPopAttrib();glEndList();majorRiverAtlas_=atlas;
    }
    glNewList(globe_,GL_COMPILE);
    const auto emit=[&](int x,int y) {
        const Vec3 p=direction(-pi/2+pi*y/latitudes,tau*x/longitudes);
        const auto sample=world.sample(p,seconds);
        auto color=world.color(sample);
        if(world.modules().enabled(Module::Snow)) {
            const float cover=static_cast<float>(smoothstep(0.,.06,referenceSnowDepth(sample)));
            color={static_cast<float>(mix(color.r,.87,cover)),static_cast<float>(mix(color.g,.92,cover)),static_cast<float>(mix(color.b,.96,cover))};
        }
        // True radius, without vertical exaggeration.
        const Vec3 v=p*(1+(sample.ocean || sample.freshwater ? sample.waterLevel : sample.elevation)/world.config().radius);
        glColor3f(color.r,color.g,color.b); glNormal3d(p.x,p.y,p.z); glVertex3d(v.x,v.y,v.z);
    };
    for(int y=0;y<latitudes;++y) {
        glBegin(GL_TRIANGLE_STRIP);
        for(int x=0;x<=longitudes;++x) { emit(x,y+1); emit(x,y); }
        glEnd();
    }
    if(atlas) glCallList(majorRiverMap_);
    glEndList(); lastGlobeTime_=seconds; globeDirty_=false;
}
FieldGeology observeGeology(const World& world,const Explorer& explorer,const Hydrology& water,const ViewState& view) {
    const auto position=view.globe ? view.globeCamera.outward : explorer.up();
    const auto column=world.geology(position);
    double top=column.surface;
    if(!view.globe) {
        top=water.ground(world,position,column.surface);
        if(explorer.underground()) {
            if(const auto cave=world.caveSite(position)) {
                const auto passage=cave->column(position);
                if(passage.valid()) top=passage.floor;
            }
        }
    }
    return {column,top};
}
void Renderer::drawGeologyGlobe(const World& world) {
    if(geologyConfig_==world.config()) {glCallList(geologyGlobe_);return;}
    if(!geologyGlobe_) geologyGlobe_=glGenLists(1);
    if(!geologyGlobe_) throw std::runtime_error("Cannot allocate geology globe");
    constexpr int rows=144,columns=288;
    struct Vertex {Vec3 up;Color color;};
    std::array<Vertex,columns> previous{},row{};
    std::array<Vec3,World::plateCount> centres{};
    glNewList(geologyGlobe_,GL_COMPILE);
    for(int y=0;y<=rows;++y) {
        const double lat=-pi/2+pi*y/rows;
        for(int x=0;x<columns;++x) {
            const auto p=direction(lat,tau*x/columns);const auto field=world.tectonics(p);
            row[x]={p,tectonicMapColor(field)};centres[field.plate-1]+=p*std::cos(lat);
        }
        if(y) {
            const auto emit=[](const Vertex& v) {glColor3f(v.color.r,v.color.g,v.color.b);glVertex3d(v.up.x,v.up.y,v.up.z);};
            glBegin(GL_TRIANGLE_STRIP);
            for(int x=0;x<=columns;++x) {emit(row[x%columns]);emit(previous[x%columns]);}
            glEnd();
        }
        previous.swap(row);
    }
    glLineWidth(2);glColor3f(.10f,.13f,.16f);glBegin(GL_LINES);
    const auto vertex=[](Vec3 point) {const auto p=normalized(point)*1.003;glVertex3d(p.x,p.y,p.z);};
    for(const auto center:centres) {
        if(length(center)<1e-8) continue;
        const auto p=normalized(center);const auto step=world.tectonics(p).velocity*.013;
        if(length(step)<.003) continue;
        const auto side=cross(p,step)*.19,tip=p+step;
        vertex(p);vertex(tip);vertex(tip);vertex(p+step*.67+side);vertex(tip);vertex(p+step*.67-side);
    }
    glEnd();glLineWidth(1);glEndList();
    geologyConfig_=world.config();glCallList(geologyGlobe_);
}
void Renderer::drawSky(const World& world,const Explorer& explorer,const ViewState& view) {
    DrawTimer timer{timings_.sky};
    starCount_=0;
    if(!view.skyEnabled || (!view.globe && explorer.underwater())) return;
    if(stars_.empty() || starSeed_!=world.config().seed) {starSeed_=world.config().seed;stars_=starCatalog(starSeed_);}
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glDisable(GL_CULL_FACE);glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_LIGHTING);glDisable(GL_FOG);glDisable(GL_TEXTURE_2D);glDisable(GL_BLEND);
    glMatrixMode(GL_PROJECTION);glPushMatrix();glMatrixMode(GL_MODELVIEW);glPushMatrix();
    const double fov=view.globe ? GlobeCamera::fov : radians(72),aspect=static_cast<double>(view.width)/view.height;
    perspective(fov,aspect,.1,2000);
    const auto forward=view.globe ? -view.globeCamera.outward : explorer.forward();
    const auto up=view.globe ? view.globeCamera.up : explorer.up();
    const auto right=normalized(cross(forward,up)),vertical=normalized(cross(right,forward));
    camera({},forward,up);
    if(!view.globe) {
        // Local altitude rings resolve the thin antisolar band at every latitude.
        static const auto dome=[] {
            constexpr std::array altitudes{-90.,-45.,-15.,-4.,-1.,0.,1.,2.,4.,6.,9.,13.,18.,25.,35.,48.,62.,76.,90.};
            std::array<std::array<Vec3,65>,altitudes.size()> rings{};
            for(std::size_t y=0;y<rings.size();++y) for(int x=0;x<=64;++x)
                rings[y][x]=direction(radians(altitudes[y]),tau*x/64);
            return rings;
        }();
        const auto eastAxis=east(up),northAxis=north(up);
        for(std::size_t y=1;y<dome.size();++y) {
            glBegin(GL_TRIANGLE_STRIP);
            for(int x=0;x<=64;++x) for(auto row:{y-1,y}) {
                const auto v=dome[row][x];const auto p=eastAxis*v.x+up*v.y+northAxis*v.z;
                const auto color=skyAt(p);glColor3f(color.r,color.g,color.b);glVertex3d(p.x*1000,p.y*1000,p.z*1000);
            }
            glEnd();
        }
    }
    const double visibility=view.globe ? 1 : lighting_.starVisibility;
    if(visibility>.001) {
        const double angle=-siderealAngle(world.config(),view.seconds),cs=std::cos(angle),sn=std::sin(angle);
        const double limit=view.globe ? 7.0 : 7*std::sqrt(visibility)-.65*std::max(0.,std::log2(4/exposure_));
        const double tangent=std::tan(fov/2);
        glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE);glEnable(GL_POINT_SMOOTH);
        for(const auto& star:stars_) {
            if(star.magnitude>limit+.5) continue;
            const auto v=star.inertialDirection;
            const Vec3 p{cs*v.x+sn*v.z,v.y,cs*v.z-sn*v.x};
            const double depth=dot(p,forward);
            if(depth<=0 || std::abs(dot(p,right))>depth*tangent*aspect || std::abs(dot(p,vertical))>depth*tangent) continue;
            const double height=std::asin(clamp(dot(p,explorer.up()),-1.0,1.0));
            if(!view.globe && height<lighting_.horizon) continue;
            const double extinction=view.globe ? 1 : std::exp(-.06*relativeAirMass(height)*lighting_.airDensity);
            const double strength=std::sqrt(visibility)*extinction*(1-smoothstep(limit-.5,limit+.5,star.magnitude))*
                clamp(std::pow(10.,-.16*(star.magnitude-1)),.06,1.0);
            glPointSize(static_cast<float>(star.magnitude<1.5 ? 2.7 : (star.magnitude<3 ? 1.8 : 1.0)));
            glColor4f(star.color.r,star.color.g,star.color.b,static_cast<float>(strength));
            glBegin(GL_POINTS);glVertex3d(p.x*999,p.y*999,p.z*999);glEnd();++starCount_;
        }
        glDisable(GL_POINT_SMOOTH);glDisable(GL_BLEND);
    }
    if(view.globe || lighting_.direct>.0001) {
        const auto sun=lighting_.sun,solarRight=east(sun),solarUp=normalized(cross(solarRight,sun));
        const double radius=std::tan(lighting_.angularRadius)*998;
        const double peak=view.globe ? 1 : std::max({lighting_.sunlight.r,lighting_.sunlight.g,lighting_.sunlight.b,.001f});
        const double intensity=view.globe ? 1 : clamp(lighting_.direct*4,0.0,1.0);
        const Color color=view.globe ? Color{1,.97f,.90f} : Color{static_cast<float>(lighting_.sunlight.r/peak),static_cast<float>(lighting_.sunlight.g/peak),static_cast<float>(lighting_.sunlight.b/peak)};
        glBegin(GL_TRIANGLE_FAN);
        glColor3f(static_cast<float>(color.r*intensity),static_cast<float>(color.g*intensity),static_cast<float>(color.b*intensity));
        glVertex3d(sun.x*998,sun.y*998,sun.z*998);
        for(int i=0;i<=40;++i) {
            const auto p=sun*998+(solarRight*std::cos(tau*i/40)+solarUp*std::sin(tau*i/40))*radius;
            glColor3f(static_cast<float>(color.r*intensity*.65),static_cast<float>(color.g*intensity*.65),static_cast<float>(color.b*intensity*.65));
            glVertex3d(p.x,p.y,p.z);
        }
        glEnd();
    }
    if(dot(forward,lighting_.moon.direction)>0) drawMoon(view.globe);
    if(!view.globe) drawAtmosphericSky(world,explorer,view);
    glMatrixMode(GL_MODELVIEW);glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);glPopAttrib();
}
void Renderer::drawMoon(bool globe) {
    const auto& m=lighting_.moon;
    if(!globe && (m.elevation<lighting_.horizon-m.angularRadius || lighting_.moonTransmission<.0001)) return;
    const auto right=east(m.direction),vertical=normalized(cross(right,m.direction));
    const double radius=std::tan(m.angularRadius);
    const auto background=globe ? Color{} : skyAt(m.direction);
    const double transmission=globe ? 1. : lighting_.moonTransmission;
    const auto emit=[&](double ring,int sector) {
        const double angle=tau*sector/32,x=ring*std::cos(angle),y=ring*std::sin(angle);
        const Vec3 tangent=right*x+vertical*y;
        const Vec3 normal=tangent-m.direction*std::sqrt(std::max(0.,1-ring*ring));
        const double lit=std::max(0.,dot(normal,lighting_.sun));
        const double radiance=transmission*(.95*std::sqrt(lit)+.010*(1-m.illuminated));
        const auto p=m.direction+tangent*radius;
        glColor3f(static_cast<float>(std::min(1.,background.r+radiance)),
                  static_cast<float>(std::min(1.,background.g+.97*radiance)),static_cast<float>(std::min(1.,background.b+.88*radiance)));
        glVertex3d(p.x*998,p.y*998,p.z*998);
    };
    for(int ring=0;ring<7;++ring) {
        glBegin(GL_TRIANGLE_STRIP);
        for(int sector=0;sector<=32;++sector) {emit(ring/7.,sector);emit((ring+1)/7.,sector);}
        glEnd();
    }
}
void Renderer::drawAtmosphericSky(const World& world,const Explorer& explorer,const ViewState& view) {
    DrawTimer timer{timings_.phenomena};
    const auto mesh=atmosphericSky(world.config(),explorer.up(),explorer.altitude(),view.seconds,phenomenaSeconds_,phenomena_);
    opticalTriangles_=mesh.size()/3;if(mesh.empty()) return;
    glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glBegin(GL_TRIANGLES);
    for(const auto& v:mesh) {glColor4f(v.color.r,v.color.g,v.color.b,v.alpha);glVertex3d(v.direction.x*997,v.direction.y*997,v.direction.z*997);}
    glEnd();
}
void Renderer::prepareFauna(const World& world,const Explorer& explorer,const Fauna& fauna,bool shadows,Vec3 sun) {
    DrawTimer timer{timings_.fauna};deerFaces_.clear();deerShadows_.clear();deerCount_=0;
    if(explorer.underground() || !world.modules().enabled(Module::Fauna)) return;
    const auto local=[&](Vec3 p){return Vec3{dot(p,east_),dot(p,anchor_),dot(p,north_)};};
    std::vector<Triangle> casters;
    for(const auto& deer:fauna.visible(explorer.up())) {
        const double range=length(deer.up-explorer.up())*world.config().radius;
        const auto delta=deer.up*(world.config().radius+deer.elevation+1)-explorer.up()*(world.config().radius+explorer.altitude());
        if(dot(delta,explorer.forward())<-3) continue;
        const auto right=normalized(cross(deer.up,deer.heading));
        const auto base=deer.up*(world.config().radius+deer.elevation)-anchor_*world.config().radius;
        const auto transform=[&](Vec3 v){return local(base+right*v.x+deer.up*v.y+deer.heading*v.z);};
        for(const auto& face:deerMesh(deer,range>60)) {
            const Triangle t{transform(face.triangle.a),transform(face.triangle.b),transform(face.triangle.c)};
            if(range<SurfaceRay::range+4) surfaceRay_.consider(t.a,t.b,t.c,SurfaceKind::Animal,deer.id);
            deerFaces_.push_back({t,face.color});if(shadows && range<160) casters.push_back(t);
        }
        ++deerCount_;
    }
    if(!casters.empty()) deerShadows_=shadowVolume(casters,local(sun),150,.015);
}
void Renderer::emitFauna() {
    glBegin(GL_TRIANGLES);
    for(const auto& f:deerFaces_) {
        const auto& t=f.triangle;const auto n=normalized(cross(t.b-t.a,t.c-t.a));glNormal3d(n.x,n.y,n.z);glColor3f(f.color.r,f.color.g,f.color.b);
        for(const auto p:{t.a,t.b,t.c}) glVertex3d(p.x,p.y,p.z);
    }
    glEnd();
}
void Renderer::prepareGrass(const World& world,const Explorer& explorer,const Simulation& simulation,const ViewState& view,double speed,Vec3 eye) {
    const auto local=[&](Vec3 p){return Vec3{dot(p,east_),dot(p,anchor_),dot(p,north_)};};
    const auto radius=world.config().radius;
    const auto foot=explorer.up()*(radius+explorer.altitude()-Explorer::eyeHeight);
    const double height=explorer.altitude()-simulation.water.ground(world,explorer.up());
    grassDraw_={anchor_*radius,east_,anchor_,north_,eye,{},{},std::remainder(view.seconds*.8,tau),
        (1-smoothstep(12,40,height))*(1-smoothstep(25,100,speed)),view.surfaceStyle==SurfaceStyle::Wireframe};
    if(explorer.underwater() || explorer.underground() || grassRoots_.empty() || !world.modules().enabled(Module::SurfaceDetail)) grassDraw_.visibility=0;
    const auto velocity=simulation.weather.windEnabled() ? simulation.weather.sample(explorer.up()).velocity : Vec3{};
    const double modelDt=view.paused ? 0 : std::min(120.,view.frameSeconds*view.timeScale);
    std::vector<GrassCollider> contacts;contacts.reserve(32);
    contacts.push_back({grassPlayer_.value_or(foot),foot,.45,1.8});
    if(const auto& actor=explorer.opponent();actor && !actor->underground && length(actor->up-explorer.up())*radius<grassRadius) {
        const auto position=actor->position(radius);
        contacts.push_back({position,position,.38,1.8});
    }
    bool moving=grassPlayer_ && length(foot-*grassPlayer_)>1e-5;grassPlayer_=foot;
    std::unordered_map<std::uint64_t,Vec3> actors;
    if(world.modules().enabled(Module::Fauna)) for(const auto& deer:simulation.fauna.visible(explorer.up(),grassRadius)) {
        const auto position=deer.up*(radius+deer.elevation);
        const auto found=grassActors_.find(deer.id);const auto before=found==grassActors_.end() ? position : found->second;
        moving=moving || length(position-before)>1e-5;
        if(contacts.size()<32) contacts.push_back({before,position,.5*deer.size,1.5*deer.size});
        actors.emplace(deer.id,position);
    }
    grassActors_=std::move(actors);
    // Navigation remains available on pause; stationary vegetation freezes.
    const double contactDt=view.paused ? (moving ? std::min(120.,view.frameSeconds) : 0) : modelDt;
    {
        DrawTimer timer{timings_.foliage};
        const bool enabled=view.foliageEnabled && !explorer.underground() && world.modules().enabled(Module::SurfaceDetail);
        if(enabled) foliageField_.advance(modelDt,contactDt,velocity,explorer.up()*(radius+explorer.altitude()),contacts);
        const ViewFrustum frustum(eye,local(explorer.forward()),local(explorer.up()),radians(72),
            static_cast<double>(view.width)/view.height,surfaceNearPlane(explorer,explorer.underwater(),view),400000);
        foliagePainter_.prepare(foliageField_,{east_,anchor_,north_,std::remainder(view.seconds*.8,tau),clamp(length(velocity)/12,0.,1.),enabled},frustum);
    }
    if(grassDraw_.visibility<=0) return;
    DrawTimer timer{timings_.grass};
    grassField_.synchronize(world.config(),explorer.up(),grassRoots_,grassGroundDirty_);grassGroundDirty_=false;
    const Vec3 wind{dot(velocity,grassField_.eastAxis()),0,dot(velocity,grassField_.northAxis())};
    advanceGrassSpring(grassWindShort_,grassWindTarget(wind,false),modelDt,2.2);
    advanceGrassSpring(grassWindTall_,grassWindTarget(wind,true),modelDt,1.1);
    const auto toMesh=[&](Vec3 bend){return local(grassField_.eastAxis()*bend.x+grassField_.northAxis()*bend.z);};
    grassDraw_.windShort=toMesh(grassWindShort_.bend);grassDraw_.windTall=toMesh(grassWindTall_.bend);
    grassField_.advance(contactDt,contacts);
}
void Renderer::discardSunUpload() {
    if(sunUpload_ && sunUpload_->lists) glDeleteLists(sunUpload_->lists,static_cast<GLsizei>(sunUpload_->chunks));
    sunUpload_.reset();
}
void Renderer::drawShadows(Vec3 sun,bool textured) {
    DrawTimer timer{timings_.shadows};
    constexpr std::size_t chunk=3072;
    if(sunJob_.valid() && sunJob_.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        auto result=sunJob_.get();
        if(result.revision==shadowRevision_ && !shadowDirty_) {
            discardSunUpload();SunUpload upload;upload.shadow=std::move(result);
            upload.chunks=std::max<std::size_t>(1,(upload.shadow.volume.size()*3+chunk-1)/chunk);
            upload.lists=glGenLists(static_cast<GLsizei>(upload.chunks));
            if(!upload.lists) throw std::runtime_error("Cannot allocate streamed sunlight shadows");
            sunUpload_=std::move(upload);
        }
    }
    if(shadowDirty_) {
        DrawTimer buildTimer{timings_.shadowBuild};
        discardSunUpload();
        std::vector<Triangle> casters=terrainCasters_;casters.insert(casters.end(),objectCasters_.begin(),objectCasters_.end());
        const auto volume=shadowVolume(casters,sun);shadowCount_=volume.size();
        glNewList(shadows_,GL_COMPILE);glBegin(GL_TRIANGLES);
        for(const auto& t:volume) for(const auto p:{t.a,t.b,t.c}) glVertex3d(p.x,p.y,p.z);
        glEnd();glEndList();shadowSun_=sun;shadowDirty_=false;
    } else {
        if(sunUpload_) {
            DrawTimer buildTimer{timings_.shadowBuild};const auto start=std::chrono::steady_clock::now();auto& upload=*sunUpload_;
            // Each list closes within the frame; old complete shadows stay live.
            do {
                glNewList(upload.lists+static_cast<GLuint>(upload.next),GL_COMPILE);glBegin(GL_TRIANGLES);
                const auto& volume=upload.shadow.volume;const auto first=upload.next*chunk;
                for(std::size_t i=first;i<std::min(first+chunk,volume.size()*3);++i) {
                    const auto& t=volume[i/3];const auto p=i%3==0 ? t.a : i%3==1 ? t.b : t.c;glVertex3d(p.x,p.y,p.z);
                }
                glEnd();glEndList();++upload.next;
            } while(upload.next<upload.chunks && std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()<3);
            if(upload.next==upload.chunks) {
                glNewList(shadows_,GL_COMPILE);
                for(std::size_t i=0;i<upload.chunks;++i) glCallList(upload.lists+static_cast<GLuint>(i));
                glEndList();if(sunChunks_) glDeleteLists(sunChunks_,sunChunksCount_);
                sunChunks_=upload.lists;sunChunksCount_=static_cast<GLsizei>(upload.chunks);upload.lists=0;
                shadowSun_=upload.shadow.sun;shadowCount_=upload.shadow.volume.size();sunUpload_.reset();++shadowUploads_;
            }
        }
        if(!sunJob_.valid() && !sunUpload_ && length(sun-shadowSun_)>radians(.02)) {
            DrawTimer buildTimer{timings_.shadowBuild};
            auto casters=terrainCasters_;casters.insert(casters.end(),objectCasters_.begin(),objectCasters_.end());
            ++shadowJobs_;
            sunJob_=std::async(std::launch::async,[casters=std::move(casters),sun,revision=shadowRevision_] {
                return SunShadow{sun,shadowVolume(casters,sun),revision};
            });
        }
    }
    if((!shadowCount_ && deerShadows_.empty() && !explorerPainter_.shadowTriangles() && !opponentPainter_.shadowTriangles())
       || dot(sun,shadowSun_)<std::cos(radians(6))) return;
    shadowsUsed_=true;
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glDisable(GL_LIGHTING);glDisable(GL_FOG);glDisable(GL_TEXTURE_2D);glDisable(GL_BLEND);
    // Far caps can round to the receiver's depth in a 24-bit buffer. Equal depth
    // must fail the volume test, and a slope-scaled offset keeps lit caps behind
    // their receiver even at grazing angles; a fixed centimetre bias cannot do this.
    glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(1,2);
    glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);glDepthMask(GL_FALSE);glDepthFunc(GL_LESS);
    glEnable(GL_STENCIL_TEST);glStencilMask(255);glClearStencil(0);glClear(GL_STENCIL_BUFFER_BIT);glStencilFunc(GL_ALWAYS,0,255);
    glFrontFace(GL_CCW);
    // Closed-volume depth-fail counting also works with the eye inside a shadow.
    const auto volumes=[&] {
        glCallList(shadows_);glBegin(GL_TRIANGLES);
        for(const auto& t:deerShadows_) for(const auto p:{t.a,t.b,t.c}) glVertex3d(p.x,p.y,p.z);
        glEnd();explorerPainter_.cast();opponentPainter_.cast();
    };
    if(stencilOpSeparate_ && stencilWrap_) {
        // Wrapped addition and subtraction commute. Count both faces in one
        // pass without transforming every branch shadow volume twice.
        glDisable(GL_CULL_FACE);
        stencilOpSeparate_(GL_BACK,GL_KEEP,0x8507,GL_KEEP);
        stencilOpSeparate_(GL_FRONT,GL_KEEP,0x8508,GL_KEEP);
        volumes();
    } else {
        glEnable(GL_CULL_FACE);
        glCullFace(GL_FRONT);glStencilOp(GL_KEEP,stencilWrap_ ? 0x8507 : GL_INCR,GL_KEEP);volumes();
        glCullFace(GL_BACK);glStencilOp(GL_KEEP,stencilWrap_ ? 0x8508 : GL_DECR,GL_KEEP);volumes();
    }
    glPopAttrib();
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glEnable(GL_STENCIL_TEST);glStencilMask(0);glStencilFunc(GL_NOTEQUAL,0,255);glStencilOp(GL_KEEP,GL_KEEP,GL_KEEP);
    glDepthMask(GL_FALSE);glDepthFunc(GL_LEQUAL);glDisable(GL_BLEND);glEnable(GL_LIGHTING);glDisable(GL_LIGHT0);
    if(textured) {glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,detailTexture_);}
    materials_.begin(textured);glCallLists(static_cast<GLsizei>(visibleTerrain_.size()),GL_UNSIGNED_INT,visibleTerrain_.data());materials_.end();glDisable(GL_TEXTURE_2D);
    glLightModeli(GL_LIGHT_MODEL_TWO_SIDE,GL_TRUE);foliagePainter_.draw(grassDraw_.wireframe ? 1 : 0);emitFauna();
    if(explorerPainter_.shadowTriangles()) explorerPainter_.draw();
    if(opponentPainter_.shadowTriangles()) opponentPainter_.draw();
    grassPainter_.draw(grass_,grassField_,grassDraw_);
    glPopAttrib();
}
void Renderer::draw(const World& world,const Explorer& explorer,const Simulation& simulation,const ViewState& view,const LiquidSample& liquid) {
    surfaceHit_.reset();surfaceRay_={};
    if(view.globe) {explorerPainter_.reset();opponentPainter_.reset();}
    timings_={};deerCount_=0;snowCount_=coarseSnowCount_=blowingSnowCount_=0;deerFaces_.clear();deerShadows_.clear();
    opticalTriangles_=dustCount_=0;phenomena_={};phenomenaForcing_={};phenomenaForcing_.enabled=false;
    phenomenaSeconds_=view.seconds;
    if(!view.globe && !explorer.underwater() && !explorer.underground() && world.modules().enabled(Module::Phenomena)) {
        DrawTimer timer{timings_.phenomena};
        phenomenaForcing_=phenomenaForcing(world,simulation,explorer.up(),explorer.altitude(),view.seconds,view.phenomenon,phenomenaSeconds_-view.phenomenonEpoch);
        phenomena_=atmosphericPhenomena(world.config(),explorer.up(),view.seconds,phenomenaForcing_);
    }
    const double travelSpeed=dirty_ || length(previousObserver_)<.5 || view.frameSeconds<=0 ? 0 :
        length(explorer.up()-previousObserver_)*world.config().radius/view.frameSeconds;
    previousObserver_=explorer.up();
    const double detailStep=explorer.flying ? std::ldexp(2.,clamp(static_cast<int>(std::floor(std::log2(std::max(1.,travelSpeed/80)))),0,10)) : 2;
    if(detailStep>flightDetailStep_ || travelSpeed<flightDetailStep_*25 || !explorer.flying) flightDetailStep_=detailStep;
    const auto& water=simulation.water;
    const auto pack=water.snow.sample(explorer.up());
    const auto snowAir=water.snow.active() && pack.available && explorer.altitude()-pack.bed<100 && !view.globe && !explorer.underground() ?
        water.snow.atmosphere(world,simulation.weather,explorer.up(),pack.bed) : SnowAtmosphere{};
    distantTreesDrawn_=0;distantCloudCount_=0;cloudCount_=0;waterCount_=0;rainCount_=0;lightningCount_=0;stormMarkerCount_=0;riverTriangles_=0;waterShadedVertices_=0;riverShadedVertices_=0;
    glViewport(0,0,view.width,view.height);
    const auto sun=orbit(world.config(),view.seconds);
    const double rain=simulation.weather.sample(explorer.up()).rainRate*3600+simulation.rainExperiment();
    const bool atmosphere=world.modules().enabled(Module::Atmosphere);
    SkyConditions conditions;conditions.atmosphere=atmosphere;conditions.altitude=explorer.altitude();conditions.rainMmH=rain;
    if(simulation.weather.cloudsEnabled() && explorer.altitude()<simulation.weather.layerAltitude()) {
        conditions.cloudWater=simulation.weather.sample(explorer.up()).cloudWater;
        const auto eye=surfaceEye(explorer,world.config().radius);
        const double shell=world.config().radius+simulation.weather.layerAltitude();
        const auto cloudAlong=[&](Vec3 direction) {
            const double along=dot(eye,direction);
            if(along<0) return conditions.cloudWater;
            const double distance=-along+std::sqrt(std::max(0.,along*along+shell*shell-dot(eye,eye)));
            const auto point=normalized(eye+direction*distance);
            const auto air=simulation.weather.sample(point);
            return air.available ? air.cloudWater : simulation.global.sample(point).cloud;
        };
        conditions.sunCloudWater=cloudAlong(sun.sunDirection);
        conditions.moonCloudWater=cloudAlong(moonPosition(world.config(),explorer.up(),explorer.altitude(),view.seconds).direction);
    }
    if(snowAir.fallingMmH>.1) {
        conditions.cloudWater=std::max(conditions.cloudWater,1.5);
        conditions.sunCloudWater=std::max(conditions.sunCloudWater,1.5);
        conditions.moonCloudWater=std::max(conditions.moonCloudWater.value_or(0.),1.5);
    }
    if(phenomena_.enabled && view.phenomenon!=Phenomenon::Natural) {
        conditions.cloudWater=phenomenaForcing_.cloudWater;conditions.sunCloudWater=phenomenaForcing_.sunCloudWater;
        conditions.moonCloudWater=conditions.cloudWater;conditions.rainMmH=phenomenaForcing_.rainMmH;
    }
    lighting_=lighting(world.config(),explorer.up(),view.seconds,conditions);shadowsUsed_=false;starCount_=0;
    const double whiteout=clamp(1-snowAir.visibility/3000,0.,.92);
    const float snowLight=static_cast<float>(.008+.75*lighting_.daylight+.09*std::sqrt(lighting_.moonLux));
    const auto snowySky=[&](Color c){return Color{static_cast<float>(mix(c.r,snowLight,whiteout)),static_cast<float>(mix(c.g,snowLight*1.02,whiteout)),static_cast<float>(mix(c.b,snowLight*1.05,whiteout))};};
    lighting_.horizonColor=snowySky(lighting_.horizonColor);lighting_.zenith=snowySky(lighting_.zenith);lighting_.starVisibility*=1-whiteout;
    const double haze=clamp(1-phenomena_.visibility/3000,0.,.96);
    const float hazeLight=static_cast<float>(.008+.82*lighting_.daylight+.09*std::sqrt(lighting_.moonLux));
    const auto hazySky=[&](Color c,double amount) {return Color{static_cast<float>(mix(c.r,phenomena_.haze.r*hazeLight,amount)),static_cast<float>(mix(c.g,phenomena_.haze.g*hazeLight,amount)),static_cast<float>(mix(c.b,phenomena_.haze.b*hazeLight,amount))};};
    lighting_.horizonColor=hazySky(lighting_.horizonColor,haze);lighting_.zenith=hazySky(lighting_.zenith,haze*.85);lighting_.starVisibility*=1-haze;
    const float transmission=static_cast<float>(1-haze*.85);
    lighting_.sunlight={lighting_.sunlight.r*transmission,lighting_.sunlight.g*transmission,lighting_.sunlight.b*transmission};lighting_.direct*=transmission;
    lighting_.moonlight={lighting_.moonlight.r*transmission,lighting_.moonlight.g*transmission,lighting_.moonlight.b*transmission};
    lighting_.moonTransmission*=transmission;lighting_.moonLux*=transmission;lighting_.sunLux*=transmission;
    keyLight_=mainLight(lighting_);
    skyTable_.update(lighting_);
    const bool wireframe=view.surfaceStyle==SurfaceStyle::Wireframe && !view.globe;
    const bool submerged=explorer.underwater() && !view.globe;
    const double diveDepth=submerged ? std::max(0.0,liquid.level-explorer.altitude()) : 0;
    meterLux_=lighting_.skyLux+lighting_.sunLux+lighting_.moonLux;
    double caveSky=1;
    if(explorer.underground()) {
        const auto* cave=explorer.nearbyCave();
        caveSky=cave ? cave->skyView(explorer.up()) : 0.;
        meterLux_=(lighting_.skyLux+.12*(lighting_.sunLux+lighting_.moonLux))*caveSky;
    } else if(!view.globe && !dirty_ && !canopy_.empty()) {
        const auto position=(explorer.up()-anchor_)*world.config().radius;
        const auto cover=canopy_.skyView(dot(position,east_),dot(position,north_));
        if(cover<1) meterLux_*=mix(cover,1.,smoothstep(2.,std::max(4.,maximumPlantHeight_),explorer.altitude()-world.surface(explorer.up())));
    }
    if(submerged) meterLux_*=std::exp(-.16*diveDepth);
    if((explorer.underground() || submerged) && view.headlamp) meterLux_+=35;
    exposure_=view.globe ? 1. : eye_.update(meterLux_,view.realSeconds);
    keyLight_.color=exposedColor(keyLight_.color,exposure_);
    const auto ambient=exposedColor(lighting_.ambient,exposure_);
    const auto lampGain=static_cast<float>(std::sqrt(exposure_));
    const double daylight=clamp(ambient.g+keyLight_.color.g*std::max(0.,dot(keyLight_.direction,explorer.up())),0.,1.);
    const double waterLight=std::exp(-0.045*diveDepth)*daylight;
    const bool castShadows=view.shadowsEnabled && shadowSupport() && caveSky>.08 && !submerged && keyLight_.color.g>.002 && dot(keyLight_.direction,explorer.up())>0;
    const GLfloat waterFog[]{0.015f*static_cast<float>(waterLight),0.14f*static_cast<float>(waterLight),0.19f*static_cast<float>(waterLight),1};
    if(submerged) glClearColor(waterFog[0],waterFog[1],waterFog[2],1);
    else if(wireframe) glClearColor(0.008f,0.014f,0.035f,1);
    else glClearColor(0,0,0,1);
    glStencilMask(255);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT|GL_STENCIL_BUFFER_BIT);
    drawSky(world,explorer,view);
    glEnable(GL_DEPTH_TEST); glEnable(GL_LIGHTING); glDisable(GL_BLEND); glDisable(GL_LIGHT1);
    const GLfloat sunColor[]{view.globe ? 1.f : keyLight_.color.r*static_cast<float>(submerged ? .35*waterLight : 1),
        view.globe ? .98f : keyLight_.color.g*static_cast<float>(submerged ? .75*waterLight : 1),
        view.globe ? .95f : keyLight_.color.b*static_cast<float>(submerged ? waterLight : 1),1};
    glLightfv(GL_LIGHT0,GL_DIFFUSE,sunColor);
    if(view.globe) {
        grassDraw_.visibility=0;grassPainter_.draw(grass_,grassField_,grassDraw_);grassPlayer_.reset();grassActors_.clear();
        const bool geology=view.weatherLayer==WeatherLayer::Geology;
        if(!geology && (globeDirty_ || std::abs(view.seconds-lastGlobeTime_)>3600)) buildGlobe(world,view.seconds);
        perspective(GlobeCamera::fov,static_cast<double>(view.width)/view.height,0.1,20);
        camera(view.globeCamera.outward*GlobeCamera::distance,-view.globeCamera.outward,view.globeCamera.up);
        const GLfloat light[]{static_cast<float>(sun.sunDirection.x),static_cast<float>(sun.sunDirection.y),static_cast<float>(sun.sunDirection.z),0};
        glLightfv(GL_LIGHT0,GL_POSITION,light);
        const GLfloat orbitFill[]{0.006f,0.010f,0.018f,1};
        glLightModelfv(GL_LIGHT_MODEL_AMBIENT,orbitFill);
        glDisable(GL_FOG);
        if(geology) {glDisable(GL_LIGHTING);drawGeologyGlobe(world);}
        else {glCallList(globe_);glDisable(GL_LIGHTING);drawGlobalWeather(simulation.global,view);drawGlobalWater(world,view);}
        const Vec3 marker=explorer.up()*1.004;
        glPointSize(7); glColor3f(0.6f,1.0f,0.7f); glBegin(GL_POINTS); glVertex3d(marker.x,marker.y,marker.z); glEnd();
        // Sparse meridians: geographic orientation, drawn above the planet surface.
        glColor3f(0.20f,0.37f,0.42f);
        for(int lat=-60;lat<=60;lat+=30) {
            glBegin(GL_LINE_LOOP);
            for(int lon=0;lon<360;lon+=3) { const Vec3 p=direction(radians(lat),radians(lon))*1.002; glVertex3d(p.x,p.y,p.z); }
            glEnd();
        }
    } else {
        if(terrainJob_.valid() && terrainJob_.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            auto mesh=terrainJob_.get();
            if(terrainJobEpoch_==terrainEpoch_) beginUpload(std::move(mesh));
            else ++terrainDiscarded_;
        }
        advanceUpload(simulation.flora);
        const bool canopyChanged=canopySites_ && (canopyYoung_!=simulation.flora.young() || std::abs(canopyAge_-simulation.flora.days())>=90);
        if(dirty_) buildTerrain(world,explorer,water,view.seconds,simulation.flora);
        else if(!terrainJob_.valid() && !meshUpload_ && (canopyChanged || waterRevision_!=water.revision() || snowRevision_!=water.snow.revision() || (water.enabled() && water.steps()-waterSteps_>=150) ||
           length(explorer.up()-anchor_)*world.config().radius>std::max(12.0,terrainStep_*4) ||
           std::abs(explorer.altitude()-terrainEyeHeight_)>std::max(32.0,terrainStep_*4) ||
           terrainSpacing(world,explorer.up(),explorer.altitude(),flightDetailStep_)!=terrainStep_ || std::abs(view.seconds-lastTerrainTime_)>900)) {
            DrawTimer dispatch{timings_.terrain};
            // One job at a time, with no queue of stale positions. The complete
            // previous mesh stays visible while the next snapshot is prepared.
            if(world.modules().enabled(Module::Rivers)) (void)world.waterNetwork();
            terrainJobEpoch_=terrainEpoch_;++terrainJobs_;
            const bool shadows=castShadows;
            terrainJob_=std::async(std::launch::async,[worldCopy=world,waterCopy=water,flora=simulation.flora,observer=explorer.up(),altitude=explorer.altitude(),seconds=view.seconds,step=flightDetailStep_,catalogue=treeCatalogue_,shadows,sunlight=keyLight_.direction] {
                SceneMesh scene;scene.terrain=makeTerrainMesh(worldCopy,waterCopy,observer,altitude,seconds,step,&flora,catalogue);scene.flora=flora;
                const auto& mesh=scene.terrain;const auto local=[&](Vec3 p){return Vec3{dot(p,mesh.east),dot(p,mesh.anchor),dot(p,mesh.north)};};
                scene.sun=local(sunlight);scene.hasShadows=shadows;
                scene.plants=makePlantMesh(mesh.plants,mesh.anchor,mesh.east,mesh.north,worldCopy.config().radius,flora);
                scene.grass=makeGrassMesh(mesh.grass,observer,worldCopy.config().radius,flora);
                if(shadows) {
                    auto casters=mesh.casters;
                    casters.insert(casters.end(),scene.plants.casters.begin(),scene.plants.casters.end());
                    scene.shadows=shadowVolume(casters,scene.sun);
                }
                return scene;
            });
        }
        if(std::abs(simulation.flora.days()-lastFloraDay_)>=.25 || std::abs(simulation.flora.calendarDay()-lastFloraCalendar_)>=.25 || simulation.flora.young()!=lastYoung_) {
            buildObjects(world,simulation.flora);
        }
        perspective(radians(72),static_cast<double>(view.width)/view.height,surfaceNearPlane(explorer,submerged,view),400000);
        const auto local=[&](Vec3 p) { return Vec3{dot(p,east_),dot(p,anchor_),dot(p,north_)}; };
        const Vec3 eye=local(surfaceEye(explorer,world.config().radius)-anchor_*world.config().radius);
        camera(eye,local(explorer.forward()),local(explorer.up()));
        if(view.crosshair) {
            surfaceRay_=SurfaceRay(eye,local(explorer.forward()),surfaceNearPlane(explorer,submerged,view));
            terrainPicks_.query(surfaceRay_);
        }
        if(submerged && view.headlamp) {
            glEnable(GL_LIGHT1);
            const GLfloat lamp[]{static_cast<float>(eye.x),static_cast<float>(eye.y),static_cast<float>(eye.z),1},color[]{.95f*lampGain,.94f*lampGain,.82f*lampGain,1},black[]{0,0,0,1};
            glLightfv(GL_LIGHT1,GL_POSITION,lamp); glLightfv(GL_LIGHT1,GL_DIFFUSE,color); glLightfv(GL_LIGHT1,GL_AMBIENT,black);
            glLightf(GL_LIGHT1,GL_CONSTANT_ATTENUATION,1); glLightf(GL_LIGHT1,GL_LINEAR_ATTENUATION,0.02f); glLightf(GL_LIGHT1,GL_QUADRATIC_ATTENUATION,0.0015f);
        }
        const Vec3 localSun=local(keyLight_.direction);
        const GLfloat light[]{static_cast<float>(localSun.x),static_cast<float>(localSun.y),static_cast<float>(localSun.z),0};
        glLightfv(GL_LIGHT0,GL_POSITION,light);
        const GLfloat fill[]{ambient.r,ambient.g,ambient.b,1};
        glLightModelfv(GL_LIGHT_MODEL_AMBIENT,fill);
        if(submerged) {
            const GLfloat dim[]{static_cast<float>(.025*waterLight),static_cast<float>(0.10*waterLight),static_cast<float>(0.15*waterLight),1}; glLightModelfv(GL_LIGHT_MODEL_AMBIENT,dim);
            glEnable(GL_FOG); glFogfv(GL_FOG_COLOR,waterFog); glFogi(GL_FOG_MODE,GL_EXP);
            glFogf(GL_FOG_DENSITY,static_cast<float>(0.045+std::min(0.3,liquid.sediment*0.01)));
        } else if(atmosphere && !wireframe) {
            const auto color=skyAt(normalized(explorer.forward()-explorer.up()*dot(explorer.forward(),explorer.up())));
            const GLfloat fog[]{color.r,color.g,color.b,1};
            glEnable(GL_FOG); glFogfv(GL_FOG_COLOR,fog); glFogi(GL_FOG_MODE,GL_EXP2);
            const double snowFog=snowAir.visibility<100000 ? 1.978/snowAir.visibility : 0;
            const double hazeFog=phenomena_.visibility<100000 ? 1.978/phenomena_.visibility : 0;
            glFogf(GL_FOG_DENSITY,static_cast<float>(std::max({(.000025+.000018*std::sqrt(rain))*std::exp(-std::max(explorer.altitude(),0.0)/8500),snowFog,hazeFog})));
        } else glDisable(GL_FOG);
        {
            DrawTimer timer{timings_.optics};
            materials_.prepare(world,water,anchor_,east_,north_,1-smoothstep(400,1800,travelSpeed),simulation.motion,sun.sunDirection,explorer.altitude(),view.causticsEnabled && !wireframe && !keyLight_.lunar && lighting_.direct>.002);
            waterEffects_.prepare(anchor_,east_,north_,water.directionAt(0,0),world.config().radius,daylight,simulation.motion.seconds(),simulation.motion.forcingWind());
        }
        const bool showGrid=view.surfaceStyle!=SurfaceStyle::Natural;
        if(showGrid) { glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(1.0f,1.0f); }
        if(wireframe) {
            glDisable(GL_COLOR_MATERIAL);
            const GLfloat material[]{0.018f,0.030f,0.065f,1};
            glMaterialfv(GL_FRONT_AND_BACK,GL_AMBIENT_AND_DIFFUSE,material);
        } else { glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D,detailTexture_); }
        const ViewFrustum terrainFrustum(eye,local(explorer.forward()),local(explorer.up()),radians(72),
            static_cast<double>(view.width)/view.height,surfaceNearPlane(explorer,submerged,view),400000);
        visibleTerrain_.clear();
        for(std::size_t i=0;i<terrainBatches_.size();++i) {
            const auto& batch=terrainBatches_[i];
            if(!terrainFrustum.outside(batch.center,batch.radius)) visibleTerrain_.push_back(terrainChunks_+static_cast<GLuint>(i));
        }
        glListBase(0);
        materials_.begin(!wireframe);glCallLists(static_cast<GLsizei>(visibleTerrain_.size()),GL_UNSIGNED_INT,visibleTerrain_.data());materials_.end();
        glDisable(GL_TEXTURE_2D);
        // Leaves and marine blades are thin sheets, lit from either side.
        glLightModeli(GL_LIGHT_MODEL_TWO_SIDE,GL_TRUE);
        prepareGrass(world,explorer,simulation,view,travelSpeed,eye);
        if(view.crosshair) objectPicks_.query(surfaceRay_,foliagePainter_.bends());
        {DrawTimer timer{timings_.foliage};foliagePainter_.draw(wireframe ? 1 : 0);}
        const double radius=world.config().radius;
        const auto origin=anchor_*radius,observerEye=explorer.up()*(radius+explorer.altitude());
        const auto contactAt=[&](Vec3 point,double bootElevation,bool checkIce) {
            const auto up=normalized(point);
            const auto p=local(point-origin);
            double y=0,sink=0;
            if(const auto ground=footing_.sample(p)) {
                y=ground->support();sink=ground->snowSink;
            }
            else {
                const auto localSnow=water.snow.sample(up);
                sink=Snow::bootPenetration(localSnow.depth)*localSnow.weight;
                double h=water.ground(world,up)+water.snow.walkingDepth(up);
                if(const auto cave=world.caveSite(up)) {
                    const auto column=cave->passage(up);
                    if(column.valid() && (explorer.underground() || column.ceiling>=h)) {h=column.floor;sink=0;}
                }
                y=dot(up*(radius+h)-origin,anchor_);
            }
            if(const auto rock=explorer.objectSupport(up,bootElevation+.40)) {
                const double rockY=dot(up*(radius+*rock)-origin,anchor_);
                if(rockY>=y) {y=rockY;sink=0;}
            }
            if(checkIce && !explorer.underground()) {
                const auto wet=liquidAt(world,&water,&simulation.motion,up);
                const double iceY=dot(up*(radius+wet.surfaceLevel)-origin,anchor_);
                if(wet.ice.supports && bootElevation>=wet.surfaceLevel-.08 && iceY>=y) {
                    y=iceY;sink=0;
                }
            }
            return BodyContact{origin+east_*p.x+anchor_*y+north_*p.z,sink};
        };
        const auto floorAt=[&](Vec3 point){return contactAt(point,explorer.altitude()-Explorer::eyeHeight,liquid.ice.cover>0);};
        explorerPainter_.prepare({observerEye,explorer.up(),explorer.horizontalForward(),explorer.grounded(),explorer.swimming(),
            explorer.flying,explorer.swimDrive(),liquid.depth,explorer.stepViewOffset(),explorer.pitch(),view.hands,view.swordMotion},
            view.frameSeconds,floorAt,origin,east_,north_,anchor_,keyLight_.direction,castShadows && !explorer.underground());
        const auto& actor=explorer.opponent();
        const double actorRange=actor ? length(actor->position(radius)-observerEye) : 0.;
        if(actor && actor->underground==explorer.underground() && actorRange<120.) {
            const auto actorFloor=[&](Vec3 point) {
                // Beyond the local footing grid, use the stored tangent plane
                // instead of resampling the planet for every point on a boot.
                if(actorRange>48.) return BodyContact{point+actor->up*dot(actor->position(radius)-point,actor->up)};
                return contactAt(point,actor->elevation,false);
            };
            const auto base=actorFloor(actor->position(radius)).support;
            // Subpixel shoulder motion need not invalidate the mesh and shadow.
            opponentPainter_.prepare({base+actor->up*Explorer::eyeHeight,actor->up,actor->forward},
                actorRange<18. ? view.frameSeconds : 0.,actorFloor,origin,east_,north_,anchor_,keyLight_.direction,castShadows && !actor->underground);
            if(view.crosshair) opponentPainter_.pickOpponent(surfaceRay_);
        } else if(opponentPainter_.triangles()) opponentPainter_.reset();
        if(!explorer.underground() || !caveCount_) {explorerPainter_.draw();opponentPainter_.draw();}
        prepareFauna(world,explorer,simulation.fauna,castShadows,keyLight_.direction);
        emitFauna();
        {DrawTimer timer{timings_.grass};grassPainter_.draw(grass_,grassField_,grassDraw_);}
        glLightModeli(GL_LIGHT_MODEL_TWO_SIDE,GL_FALSE);
        if(caveCount_>0) {
            glPushAttrib(GL_ENABLE_BIT|GL_LIGHTING_BIT);
            glDisable(GL_LIGHT0); glDisable(GL_FOG);
            const float bounce=static_cast<float>(.12*std::max(0.,dot(keyLight_.direction,explorer.up())));
            const GLfloat entrance[]{ambient.r+bounce*keyLight_.color.r,ambient.g+bounce*keyLight_.color.g,ambient.b+bounce*keyLight_.color.b,1};
            glLightModelfv(GL_LIGHT_MODEL_AMBIENT,entrance);
            if(view.headlamp) {
                glEnable(GL_LIGHT1);
                const GLfloat lamp[]{static_cast<float>(eye.x),static_cast<float>(eye.y),static_cast<float>(eye.z),1};
                const GLfloat color[]{lampGain,.94f*lampGain,.80f*lampGain,1},black[]{0,0,0,1};
                glLightfv(GL_LIGHT1,GL_POSITION,lamp); glLightfv(GL_LIGHT1,GL_DIFFUSE,color); glLightfv(GL_LIGHT1,GL_AMBIENT,black);
                glLightf(GL_LIGHT1,GL_CONSTANT_ATTENUATION,1); glLightf(GL_LIGHT1,GL_LINEAR_ATTENUATION,0.015f);
                glLightf(GL_LIGHT1,GL_QUADRATIC_ATTENUATION,0.0018f);
            }
            glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D,detailTexture_); materials_.begin(!wireframe);glCallList(caves_);materials_.end(); glDisable(GL_TEXTURE_2D);
            if(explorer.onCaveRope()) {
                const auto* site=explorer.nearbyCave();
                if(site && site->karst) {
                    glPushAttrib(GL_CURRENT_BIT|GL_ENABLE_BIT|GL_LINE_BIT);
                    glDisable(GL_LIGHTING);glDisable(GL_TEXTURE_2D);glLineWidth(2);
                    glColor3f(.70f,.45f,.17f);glBegin(GL_LINE_STRIP);
                    for(auto point:shaftRope(*site).points) {
                        const auto v=local(site->directionAt(point.x,point.z+.47)*(radius+point.y+.20)-origin);
                        glVertex3d(v.x,v.y,v.z);
                    }
                    glEnd();glPopAttrib();
                }
            }
            if(explorer.underground()) {explorerPainter_.draw();opponentPainter_.draw();}
            glPopAttrib(); // Restore the outdoor fog and light before the shadow receiver pass.
        }
        if(castShadows)
            drawShadows(localSun,!wireframe);
        if(!submerged && !explorer.underground()) drawDistantTrees(explorer,view,eye,wireframe);
        glDisable(GL_POLYGON_OFFSET_FILL); glEnable(GL_COLOR_MATERIAL);
        glDisable(GL_TEXTURE_2D); if(!submerged) glDisable(GL_FOG); glDisable(GL_LIGHTING);
        if(showGrid) {
            glDepthFunc(GL_LEQUAL); glDepthMask(GL_FALSE);
            glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
            glEnable(GL_LINE_SMOOTH); glHint(GL_LINE_SMOOTH_HINT,GL_NICEST); glLineWidth(1.0f);
            glCallList(terrainGrid_);
            if(wireframe || caveCount_>0) {
                glDisable(GL_COLOR_MATERIAL); glEnable(GL_LIGHTING);
                const GLfloat black[]{0,0,0,1}, cyan[]{0.12f,0.64f,0.78f,1};
                glMaterialfv(GL_FRONT_AND_BACK,GL_AMBIENT_AND_DIFFUSE,black);
                glMaterialfv(GL_FRONT_AND_BACK,GL_EMISSION,cyan);
                glPolygonMode(GL_FRONT_AND_BACK,GL_LINE);
                if(wireframe) foliagePainter_.draw(2);
                glCallList(caves_);
                glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
                glMaterialfv(GL_FRONT_AND_BACK,GL_EMISSION,black);
                glEnable(GL_COLOR_MATERIAL); glDisable(GL_LIGHTING);
            }
            glDisable(GL_LINE_SMOOTH); glDisable(GL_BLEND);
            glDepthMask(GL_TRUE); glDepthFunc(GL_LESS);
        }
        if(phenomena_.visibility<100000 && !wireframe) glEnable(GL_FOG);
        drawWater(world,explorer,simulation,view,daylight);
        drawRivers(world,explorer,simulation,view,daylight);
        if(const auto& hit=surfaceRay_.closest()) surfaceHit_=hit->transformed(origin,east_,anchor_,north_);
        if(explorer.swimming() && !submerged && !explorer.underground() && liquid.ice.cover<.001 && !wireframe)
            explorerPainter_.drawThroughWater(surfaceEye(explorer,radius),Explorer::eyeHeight+liquid.surfaceLevel-explorer.altitude(),
                                              liquid.depth,liquid.sediment,shadowsUsed_);
        if(!submerged) {
            drawWeather(world,explorer,simulation,view);
            if(!explorer.underground())
                drawPrecipitation(world,explorer,simulation,view,surfaceEye(explorer,radius),snowAir);
            drawDust(world,explorer);
        }
    }
    tone_.apply(view.width,view.height,view.gamma,view.brightness);
    drawHud(world,explorer,simulation,view);
}
void Renderer::drawWater(const World& world,const Explorer& explorer,const Simulation& simulation,const ViewState& view,double daylight) {
    DrawTimer timer{timings_.water};
    const auto& water=simulation.water; const auto& motion=simulation.motion;
    const bool oceanEnabled=world.modules().enabled(Module::Ocean);
    if(!water.enabled() && !oceanEnabled && !world.modules().enabled(Module::InlandWaters)) return;
    const auto local=[&](Vec3 p) { return Vec3{dot(p,east_),dot(p,anchor_),dot(p,north_)}; };
    const double radius=world.config().radius,sea=world.config().seaLevel;
    const Vec3 origin=anchor_*radius,eye=surfaceEye(explorer,radius);
    const Vec3 sun=keyLight_.direction;
    auto& vertices=waterFrame_;auto& triangles=waterDraw_;
    vertices.clear();triangles.clear();waterOpticalDraw_.clear();waterActiveTriangles_.clear();wetSand_.clear();
    waterSurface_.update(world,water,waterVertices_,waterTriangles_,anchor_,east_,north_);
    const auto& surface=waterSurface_.points();
    constexpr GLuint hidden=std::numeric_limits<GLuint>::max();
    waterVertexIndex_.assign(waterVertices_.size(),hidden);waterOutside_.resize(waterVertices_.size());
    const ViewFrustum frustum(local(eye-origin),local(explorer.forward()),local(explorer.up()),radians(72),
        static_cast<double>(view.width)/view.height,surfaceNearPlane(explorer,explorer.underwater(),view),400000);
    // Include the second harmonics and maximum local wash in the culling margin.
    const auto shoreWaves=motion.shoreWaves();
    const double waveBound=motion.displacementBound();
    const double seaWash=ShoreWaves::amplitude(shoreWaves.height,true),lakeWash=ShoreWaves::amplitude(shoreWaves.height,false);
    const bool wire=view.surfaceStyle==SurfaceStyle::Wireframe;
    const bool stormSea=shoreWaves.height>.8 && !wire;
    if(!wire && world.modules().enabled(Module::Atmosphere)) glEnable(GL_FOG);
    for(const auto i:waterSurface_.wetVertices()) {
        const auto& p=surface[i];
        const double wave=std::min(waveBound,WaterMotion::depthLimit(p.depth))*p.ice.waveFactor();
        const double swash=(p.ocean ? seaWash : lakeWash)*std::min(p.shoreOpen,p.ice.waveFactor());
        waterOutside_[i]=frustum.outside(p.base,std::max(wave,swash));
    }
    for(const auto index:waterSurface_.wetTriangles()) {
        const auto& t=waterTriangles_[index];
        if(waterOutside_[t[0]] & waterOutside_[t[1]] & waterOutside_[t[2]]) continue;
        waterActiveTriangles_.push_back(index);
        for(const auto i:t) waterVertexIndex_[i]=0;
    }
    const bool opticalWater=!wire && waterEffects_.programmable();
    const bool simpleFoam=!wire && !opticalWater;
    const double roughSea=smoothstep(.35,5.,shoreWaves.height);
    const Color foamColor{static_cast<float>(.78*daylight),static_cast<float>(.90*daylight),static_cast<float>(.89*daylight)};
    const auto tint=[&](Color& color,double amount) {
        color={static_cast<float>(mix(color.r,foamColor.r,amount)),static_cast<float>(mix(color.g,foamColor.g,amount)),
               static_cast<float>(mix(color.b,foamColor.b,amount))};
    };
    for(const auto i:waterSurface_.wetVertices()) {
        const auto& v=waterVertices_[i];if(waterVertexIndex_[i]==hidden) continue;
        const auto& ground=surface[i].ground;const double depth=surface[i].depth;
        const bool ocean=surface[i].ocean;
        double level=ocean ? sea : v.altitude+depth;
        const auto wave=motion.waves(v.up,std::max(0.0,depth),ocean,v.spacing*2);
        const auto& ice=surface[i].ice;
        const auto swash=shoreWaves.sample(v.up,depth,ocean,surface[i].shoreDistance,std::min(surface[i].shoreOpen,ice.waveFactor()),v.spacing,surface[i].shoreSill);
        const double rise=mix(wave.height*ice.waveFactor(),swash.rise,swash.blend);
        const double liveDepth=depth+rise;
        const auto previousDepth=static_cast<float>(liveDepth+(swash.previousRise-swash.rise)*swash.blend);
        const double foam=explorer.underwater() ? 0 : swash.foam;
        level+=rise+ice.freeboard;
        const Vec3 position=v.up*(radius+level);
        const Vec3 normal=normalized(v.up-wave.gradient*(ice.waveFactor()*(1-swash.blend))),towardEye=normalized(eye-position);
        const double incidence=std::abs(dot(normal,towardEye));
        const double grazing=1-incidence,grazing2=grazing*grazing;
        const double fresnel=0.02+0.98*grazing2*grazing2*grazing;
        const Vec3 reflected=normal*(2*dot(normal,sun))-sun;
        const double glint=std::max(0.,dot(reflected,towardEye)),glint2=glint*glint,glint4=glint2*glint2,glint8=glint4*glint4;
        const double glint16=glint8*glint8,glint32=glint16*glint16;
        const double shine=explorer.underwater() ? 0 : glint32*glint32*glint8;
        const double mud=ground.available ? 1-std::exp(-ground.sedimentKgM3/12) : 0;
        const double breaker=roughSea*swash.foam*(1-smoothstep(.12,.45+.16*std::min(shoreWaves.height,12.),liveDepth));
        const double whitecap=explorer.underwater() || !ocean ? 0 : std::max(wave.whitecap*ice.waveFactor()*(1-swash.blend),breaker*.80);
        const double face=ocean ? clamp(dot(normal,sun)-dot(v.up,sun),-.35,.4)*(1.7*roughSea)*ice.waveFactor() : 0;
        const double light=daylight*(1+face);
        const Color clear=v.wetland ? Color{.12f,.20f,.10f} : v.inland ? Color{.035f,.24f,.22f} : Color{0.025f,0.29f,0.37f};
        const Color silt{0.39f,0.29f,0.12f};
        const auto sky=skyAt(normal*(2*dot(normal,towardEye))-towardEye);
        Color color=wire ? Color{0.035f,0.11f,0.18f} : Color{
            static_cast<float>(mix(mix(clear.r,silt.r,mud)*light,sky.r,fresnel)+shine*keyLight_.color.r*.75),
            static_cast<float>(mix(mix(clear.g,silt.g,mud)*light,sky.g,fresnel)+shine*keyLight_.color.g*.75),
            static_cast<float>(mix(mix(clear.b,silt.b,mud)*light,sky.b,fresnel)+shine*keyLight_.color.b*.75)};
        double alpha=openWaterOpacity(liveDepth,fresnel)*smoothstep(0,0.035,liveDepth);
        if(!wire && ice.cover>0) {
            const double opaque=1-ice.transmission;
            color={static_cast<float>(mix(color.r,mix(.16,.70,opaque)*light+shine*.28*keyLight_.color.r,ice.cover)),static_cast<float>(mix(color.g,mix(.35,.82,opaque)*light+shine*.28*keyLight_.color.g,ice.cover)),static_cast<float>(mix(color.b,mix(.43,.88,opaque)*light+shine*.28*keyLight_.color.b,ice.cover))};
            alpha=mix(alpha,(.18+.78*opaque+.25*fresnel)*smoothstep(0,.035,depth),ice.cover);
        }
        if(simpleFoam && whitecap>0) {tint(color,.80*whitecap);alpha=std::max(alpha,.84*whitecap);}
        if(simpleFoam && foam>0 && liveDepth>0) {
            const double amount=.72*foam*(1-smoothstep(.008,.13,liveDepth));
            tint(color,amount);alpha=std::max(alpha,amount*.8);
        }
        waterVertexIndex_[i]=static_cast<GLuint>(vertices.size());
        vertices.push_back({local(position-origin),color,static_cast<float>(clamp(alpha,0.0,0.98)),liveDepth,
            {static_cast<float>(liveDepth),static_cast<float>(foam),static_cast<float>(ice.cover),static_cast<float>(ice.thickness)},
            static_cast<float>(whitecap),ocean && !explorer.underwater() ? static_cast<float>(roughSea*ice.waveFactor()*smoothstep(.03,1.,liveDepth)) : 0.f,previousDepth});
        ++waterShadedVertices_;
    }
    if(stormSea) {
        // At a grazing angle a distant wave can project over a nearer one.
        // Draw the transparent height field back to front, keeping the scene
        // depth available for submerged limbs and the following river pass.
        stormDrawOrder_.clear();
        const auto sight=local(explorer.forward());
        for(const auto index:waterActiveTriangles_) {
            const auto& t=waterTriangles_[index];
            const auto center=vertices[waterVertexIndex_[t[0]]].position+vertices[waterVertexIndex_[t[1]]].position+vertices[waterVertexIndex_[t[2]]].position;
            stormDrawOrder_.emplace_back(static_cast<float>(dot(center,sight)),index);
        }
        std::sort(stormDrawOrder_.rbegin(),stormDrawOrder_.rend());
        for(std::size_t j=0;j<stormDrawOrder_.size();++j) waterActiveTriangles_[j]=stormDrawOrder_[j].second;
    }
    constexpr double wetDepth=.0005;
    const auto pickWater=[&](const WaterDrawVertex& a,const WaterDrawVertex& b,const WaterDrawVertex& c) {
        if(view.crosshair) surfaceRay_.consider(a.position,b.position,c.position,SurfaceKind::Water,0,
            {a.optics[2],b.optics[2],c.optics[2]});
    };
    for(const auto index:waterActiveTriangles_) {
        const auto& mesh=waterTriangles_[index];
        const std::array t{waterVertexIndex_[mesh[0]],waterVertexIndex_[mesh[1]],waterVertexIndex_[mesh[2]]};
        const double lowest=std::min({vertices[t[0]].depth,vertices[t[1]].depth,vertices[t[2]].depth});
        if(std::max({vertices[t[0]].depth,vertices[t[1]].depth,vertices[t[2]].depth})>wetDepth) {
            const auto& a=vertices[t[0]];const auto& b=vertices[t[1]];const auto& c=vertices[t[2]];
            const bool textured=opticalWater && (stormSea || std::max({a.whitecap,b.whitecap,c.whitecap})>.012f || std::max({a.optics[2],b.optics[2],c.optics[2]})>.001f ||
                (lowest<.27 && std::max({a.optics[1],b.optics[1],c.optics[1]})>.001f));
            auto& batch=textured ? waterOpticalDraw_ : triangles;
            if(lowest>wetDepth) {
                pickWater(a,b,c);
                batch.insert(batch.end(),t.begin(),t.end());
                ++waterCount_;continue;
            }
            // Only the moving shoreline adds vertices. The rest of the water
            // uses the shared grid, including its original transparency order.
            std::array<GLuint,4> clipped{};std::size_t count=0;
            for(std::size_t j=0;j<3;++j) {
                const auto k=t[j];const auto& from=vertices[k];const auto& to=vertices[t[(j+1)%3]];
                const bool inside=from.depth>wetDepth;
                if(inside) clipped[count++]=k;
                if(inside==(to.depth>wetDepth)) continue;
                const double fraction=(from.depth-wetDepth)/(from.depth-to.depth);
                WaterDrawVertex edge{from.position+(to.position-from.position)*fraction,
                    {static_cast<float>(mix(from.color.r,to.color.r,fraction)),static_cast<float>(mix(from.color.g,to.color.g,fraction)),static_cast<float>(mix(from.color.b,to.color.b,fraction))},0,0};
                edge.roughness=static_cast<float>(mix(from.roughness,to.roughness,fraction));
                edge.whitecap=static_cast<float>(mix(from.whitecap,to.whitecap,fraction));
                for(std::size_t component=0;component<4;++component)
                    edge.optics[component]=static_cast<float>(mix(from.optics[component],to.optics[component],fraction));
                if(simpleFoam) {
                    const double amount=.58*edge.optics[1];tint(edge.color,amount);edge.alpha=static_cast<float>(amount*.7);
                }
                clipped[count++]=static_cast<GLuint>(vertices.size());vertices.push_back(edge);
            }
            for(std::size_t j=1;j+1<count;++j) {
                pickWater(vertices[clipped[0]],vertices[clipped[j]],vertices[clipped[j+1]]);
                batch.push_back(clipped[0]);batch.push_back(clipped[j]);batch.push_back(clipped[j+1]);++waterCount_;
            }
        }
        if(lowest<0 && !wire && !explorer.underwater() &&
           std::any_of(t.begin(),t.end(),[&](auto k){return vertices[k].previousDepth>0;}) &&
           std::any_of(t.begin(),t.end(),[&](auto k){return vertices[k].previousDepth>vertices[k].depth+.0002;})) {
            std::array<SwashTrailPoint,3> bed{};
            for(std::size_t j=0;j<3;++j) {
                const auto k=mesh[j];const auto& p=surface[k];const auto& v=vertices[t[j]];
                bed[j]={p.base-local(waterVertices_[k].up)*(p.depth+p.ice.freeboard),v.depth,v.previousDepth};
            }
            std::array<SwashTrailPoint,5> film{};
            const auto n=clipSwashTrail(bed,film);
            for(std::size_t j=1;j+1<n;++j) for(auto k:{std::size_t{0},j,j+1})
                wetSand_.push_back({film[k].bed,static_cast<float>(.32*smoothstep(0,.045,film[k].previousDepth))});
        }
    }
    glDisable(GL_LIGHTING); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE); glDepthFunc(GL_LEQUAL);
    glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-1,-1);
    if(!wetSand_.empty()) {
        glBegin(GL_TRIANGLES);
        for(const auto& v:wetSand_) {
            glColor4f(static_cast<float>(.025*daylight),static_cast<float>(.045*daylight),static_cast<float>(.05*daylight),v.alpha);
            glVertex3d(v.bed.x,v.bed.y,v.bed.z);
        }
        glEnd();
    }
    if(!triangles.empty() || !waterOpticalDraw_.empty()) {
        static_assert(sizeof(Color)==3*sizeof(float));
        static_assert(offsetof(WaterDrawVertex,roughness)==offsetof(WaterDrawVertex,whitecap)+sizeof(float));
        static_assert(offsetof(WaterDrawVertex,alpha)==offsetof(WaterDrawVertex,color)+sizeof(Color));
        glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
        glEnableClientState(GL_VERTEX_ARRAY);glEnableClientState(GL_COLOR_ARRAY);
        glDisableClientState(GL_NORMAL_ARRAY);glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glTexCoordPointer(4,GL_FLOAT,sizeof(WaterDrawVertex),vertices.front().optics.data());
        glVertexPointer(3,GL_DOUBLE,sizeof(WaterDrawVertex),&vertices.front().position.x);
        glColorPointer(4,GL_FLOAT,sizeof(WaterDrawVertex),&vertices.front().color.r);
        const auto draw=[](const std::vector<GLuint>& batch) {
            glDrawElements(GL_TRIANGLES,static_cast<GLsizei>(batch.size()),GL_UNSIGNED_INT,batch.data());
        };
        if(!triangles.empty()) draw(triangles);
        if(!waterOpticalDraw_.empty()) {
            waterEffects_.begin(false);waterEffects_.seaDetailArray(sizeof(WaterDrawVertex),&vertices.front().whitecap);
            draw(waterOpticalDraw_);waterEffects_.end();
        }
        glPopClientAttrib();
        const auto& last=vertices[waterOpticalDraw_.empty() ? triangles.back() : waterOpticalDraw_.back()];
        glColor4f(last.color.r,last.color.g,last.color.b,last.alpha);
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    if(view.surfaceStyle!=SurfaceStyle::Natural) {
        glPolygonMode(GL_FRONT_AND_BACK,GL_LINE); glBegin(GL_TRIANGLES);
        for(const auto* batch:{&triangles,&waterOpticalDraw_}) for(const auto k:*batch) {
            const auto& v=vertices[k];
            const double distance=length(v.position-local(eye-origin));
            glColor4f(0.15f,0.72f,0.86f,static_cast<float>((wire ? 0.65 : 0.22)*(1-smoothstep(70,220,distance))));
            glVertex3d(v.position.x,v.position.y,v.position.z);
        }
        glEnd(); glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
    }
    if(view.waterTracers) {
        glLineWidth(1.5f); glBegin(GL_LINES);
        for(const auto& p:water.tracers()) {
            const auto s=water.sampleLocal(p.x,p.z);
            const double speed=std::hypot(s.velocity.east,s.velocity.north);
            if(!s.available || s.depth<0.001 || s.frozenDepth>.001 || s.weight<0.99 || speed<0.005) continue;
            const auto up=water.directionAt(p.x,p.z);
            const Vec3 head=local(water.position(p.x,p.z,s.bed+s.depth+motion.waves(up,s.depth,false).height+0.025)-origin);
            const double duration=std::min(4.0,1.8/speed);
            const auto behind=water.sampleLocal(p.x-s.velocity.east*duration,p.z-s.velocity.north*duration);
            if(!behind.available || behind.depth<0.0005) continue;
            const Vec3 tail=local(water.position(p.x-s.velocity.east*duration,p.z-s.velocity.north*duration,behind.bed+behind.depth+0.025)-origin);
            glColor4f(0.55f,0.93f,1,0.70f); glVertex3d(head.x,head.y,head.z);
            glColor4f(0.55f,0.93f,1,0.08f); glVertex3d(tail.x,tail.y,tail.z);
        }
        if(oceanEnabled && motion.enabled()) for(const auto p:motion.probes()) {
            const auto flow=motion.current(p); const double speed=length(flow);if(speed<0.002) continue;
            const double depth=sea-world.elevation(p);if(depth<0.1) continue;
            if(water.iceAt(p,depth,sea,true).cover>.1) continue;
            const auto behind=normalized(p-flow*(std::min(20.0,2.0/speed)/radius));
            const Vec3 head=local(p*(radius+sea+motion.waves(p,depth).height+0.04)-origin);
            const Vec3 tail=local(behind*(radius+sea+motion.waves(behind,depth).height+0.04)-origin);
            glColor4f(0.60f,0.94f,1,0.85f); glVertex3d(head.x,head.y,head.z);
            glColor4f(0.60f,0.94f,1,0.12f); glVertex3d(tail.x,tail.y,tail.z);
        }
        glEnd(); glLineWidth(1);
    }
    glDisable(GL_BLEND); glDepthMask(GL_TRUE); glDepthFunc(GL_LESS);
}
void Renderer::drawRivers(const World& world,const Explorer& explorer,const Simulation& simulation,const ViewState& view,double daylight) {
    DrawTimer timer{timings_.rivers};
    if(!world.modules().enabled(Module::Rivers) || riverSegments_.empty()) return;
    const auto atlas=world.waterNetwork();const double radius=world.config().radius;
    const auto local=[&](Vec3 p) {const auto r=p-anchor_*radius;return Vec3{dot(r,east_),dot(r,anchor_),dot(r,north_)};};
    const Vec3 eye=surfaceEye(explorer,radius);
    const double clock=simulation.motion.seconds(),light=daylight;
    const bool moving=world.modules().enabled(Module::WaterMotion);
    const auto vector=[&](Vec3 p){return Vec3{dot(p,east_),dot(p,anchor_),dot(p,north_)};};
    const ViewFrustum frustum(local(eye),vector(explorer.forward()),vector(explorer.up()),radians(72),
        static_cast<double>(view.width)/view.height,surfaceNearPlane(explorer,explorer.underwater(),view),400000);
    glPushAttrib(GL_ALL_ATTRIB_BITS);glDisable(GL_LIGHTING);glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,riverTexture_);
    glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);glDepthFunc(GL_LEQUAL);
    glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(-1,-1);
    struct RiverVertex {Vec3 up,world,position;double u=0,v=0,depth=0;Color color{};float alpha=0;IceSample ice;};
    struct RiverRow {std::array<RiverVertex,8> vertices;unsigned columns{};unsigned char outside=63;bool shaded=false;};
    const auto row=[&](const RiverWaterRow& p,unsigned columns) {
        RiverRow result;result.columns=columns;
        for(unsigned j=0;j<columns;++j) {
            const auto& base=p.vertices[j];auto& v=result.vertices[j];
            if(j && base.lateral==p.vertices[j-1].lateral) {v=result.vertices[j-1];continue;}
            v.up=base.up;v.depth=base.depth;
            v.ice=simulation.water.iceAt(v.up,v.depth,p.level,false,p.speed);
            v.world=v.up*(radius+p.level+.008+v.ice.freeboard);
            v.position=base.base+vector(v.up)*v.ice.freeboard;
            v.u=(p.along-(moving ? clock*p.speed*v.ice.waveFactor() : 0))/8;v.v=base.lateral/8;
            result.outside&=frustum.outside(v.position);
        }
        return result;
    };
    const auto shade=[&](RiverRow& line) {
        if(line.shaded) return;
        for(unsigned j=0;j<line.columns;++j) {
            auto& v=line.vertices[j];
            if(j && v.v==line.vertices[j-1].v) {v=line.vertices[j-1];continue;}
            ++riverShadedVertices_;
            const auto toward=normalized(eye-v.world);const double fresnel=.02+.98*std::pow(1-std::abs(dot(toward,v.up)),5);
            const auto sky=skyAt(v.up*(2*dot(v.up,toward))-toward);
            v.color={static_cast<float>(mix(.055*light,sky.r,fresnel)),static_cast<float>(mix(.28*light,sky.g,fresnel)),static_cast<float>(mix(.30*light,sky.b,fresnel))};
            const auto reflected=v.up*(2*dot(v.up,toward))-toward;
            const float glint=static_cast<float>(.65*std::pow(std::max(0.,dot(reflected,keyLight_.direction)),90));
            v.alpha=static_cast<float>(clamp((.32+.55*(1-std::exp(-v.depth*.6))+.3*fresnel)*smoothstep(0,.025,v.depth),0.,.96));
            if(v.ice.cover>0) {
                const double opaque=1-v.ice.transmission;
                v.color={static_cast<float>(mix(v.color.r,mix(.16,.70,opaque)*light,v.ice.cover)),static_cast<float>(mix(v.color.g,mix(.35,.82,opaque)*light,v.ice.cover)),static_cast<float>(mix(v.color.b,mix(.43,.88,opaque)*light,v.ice.cover))};
                v.alpha=static_cast<float>(mix(v.alpha,(.18+.78*opaque+.25*fresnel)*smoothstep(0,.025,v.depth),v.ice.cover));
            }
            v.color.r+=glint*keyLight_.color.r;v.color.g+=glint*keyLight_.color.g;v.color.b+=glint*keyLight_.color.b;
        }
        line.shaded=true;
    };
    const bool iceShader=waterEffects_.begin(true);
    const auto emit=[iceShader](const RiverVertex& v) {
        glColor4f(v.color.r,v.color.g,v.color.b,v.alpha);
        if(iceShader) glTexCoord4d(v.u,v.v,v.ice.cover,v.ice.thickness);
        else glTexCoord2d(v.u,v.v); // Fixed-function texture projection needs q=1.
        glVertex3d(v.position.x,v.position.y,v.position.z);
    };
    const auto triangle=[&](const RiverVertex& a,const RiverVertex& b,const RiverVertex& c) {
        if(view.crosshair) surfaceRay_.consider(a.position,b.position,c.position,SurfaceKind::Water,0,
            {a.ice.cover,b.ice.cover,c.ice.cover});
        emit(a);emit(b);emit(c);++riverTriangles_;
    };
    glBegin(GL_TRIANGLES);
    for(const auto& strip:riverStrips_) {
        if(frustum.outside(strip.center,strip.radius)) continue;
        auto previous=row(strip.rows.front(),strip.columns);
        for(std::size_t i=1;i<strip.rows.size();++i) {
            auto next=row(strip.rows[i],strip.columns);
            if(!(previous.outside & next.outside)) {
                shade(previous);shade(next);
                for(unsigned band=0;band+1<strip.columns;++band) {
                    if(strip.columns==8 && band==3) continue; // dry crest or zero-width centre seam
                    if(previous.vertices[band].v<previous.vertices[band+1].v) {
                        triangle(previous.vertices[band],previous.vertices[band+1],next.vertices[band+1]);
                    }
                    if(next.vertices[band].v<next.vertices[band+1].v) {
                        triangle(previous.vertices[band],next.vertices[band+1],next.vertices[band]);
                    }
                }
            }
            previous=next;
        }
    }
    glEnd();waterEffects_.end();glDisable(GL_POLYGON_OFFSET_FILL);glDisable(GL_TEXTURE_2D);
    if(view.waterTracers && moving) {
        glLineWidth(1.3f);glBegin(GL_LINES);
        for(const auto& [r,s]:riverSegments_) {
            const auto a=atlas->point(r,s,0),b=atlas->point(r,s,1);const double span=b.along-a.along;
            const double speed=(a.discharge+b.discharge)/(.8*(a.width+b.width)*(a.depth+b.depth)*.5);
            for(unsigned i=0;i<36;++i) {
                const auto seed=hash64((world.config().seed+hash64(r))^hash64(s+701+i));
                const double t=std::fmod(randomUnit(seed)+clock*speed/std::max(1.,span),1.);
                const auto p=atlas->point(r,s,t),behind=atlas->point(r,s,std::max(0.,t-std::min(2.,speed*1.5)/std::max(1.,span)));
                if(length(p.up-explorer.up())*radius>220 || p.level<=world.config().seaLevel+.02) continue;
                if(simulation.water.iceAt(p.up,p.depth,p.level,false,speed).cover>.1) continue;
                const double stream=(randomUnit(seed+1)-.5)*.65;
                const auto head=local(normalized(p.up+p.left*(riverProfile(p).streamline(stream)*p.width/radius))*(radius+p.level+.025));
                const auto tail=local(normalized(behind.up+behind.left*(riverProfile(behind).streamline(stream)*behind.width/radius))*(radius+behind.level+.025));
                glColor4f(.62f*static_cast<float>(light),.88f*static_cast<float>(light),.92f*static_cast<float>(light),.65f);glVertex3d(head.x,head.y,head.z);
                glColor4f(.62f*static_cast<float>(light),.88f*static_cast<float>(light),.92f*static_cast<float>(light),.05f);glVertex3d(tail.x,tail.y,tail.z);
            }
        }
        glEnd();
    }
    glPopAttrib();
}
void Renderer::drawGlobalWater(const World& world,const ViewState& view) {
    if(view.weatherLayer!=WeatherLayer::Rivers && view.weatherLayer!=WeatherLayer::Currents) return;
    if(waterMapDirty_ || waterMapLayer_!=view.weatherLayer) {
        glNewList(waterMap_,GL_COMPILE);glDisable(GL_LIGHTING);glDisable(GL_TEXTURE_2D);glLineWidth(1.5f);
        const auto vertex=[](Vec3 p) {p=normalized(p)*1.004;glVertex3d(p.x,p.y,p.z);};
        const auto atlas=world.waterNetwork();
        if(view.weatherLayer==WeatherLayer::Rivers && world.modules().enabled(Module::Rivers)) {
            for(const auto& line:atlas->mapLines(false)) {
                const float amount=static_cast<float>(clamp(std::log1p(line.discharge)/10,0.,1.));
                glColor3f(.08f,.38f+.35f*amount,.66f+.32f*amount);
                glBegin(GL_LINE_STRIP);for(const auto p:line.points) vertex(p);glEnd();
            }
        } else if(view.weatherLayer==WeatherLayer::Currents && world.modules().enabled(Module::Ocean) && world.modules().enabled(Module::WaterMotion) && world.modules().enabled(Module::Wind)) {
            glBegin(GL_LINES);
            for(std::size_t i=0;i<atlas->nodes().size();i+=3) {
                const auto p=atlas->nodes()[i].up,current=atlas->oceanCurrent(p);const double speed=length(current);if(speed<.004) continue;
                const auto forward=normalized(current),side=normalized(cross(p,forward));const double length=clamp(speed*.22,.020,.055);
                const auto tip=normalized(p+forward*length);glColor3f(.12f,static_cast<float>(.45+.45*clamp(speed/.2,0.,1.)),.92f);
                vertex(p);vertex(tip);vertex(tip);vertex(tip-forward*(length*.35)+side*(length*.22));vertex(tip);vertex(tip-forward*(length*.35)-side*(length*.22));
            }
            glEnd();
        }
        glLineWidth(1);glEndList();waterMapDirty_=false;waterMapLayer_=view.weatherLayer;
    }
    glCallList(waterMap_);
}
void Renderer::drawGlobalWeather(const GlobalWeather& weather,const ViewState& view) {
    if(!weather.enabled() || view.weatherLayer==WeatherLayer::Off || view.weatherLayer==WeatherLayer::Rivers || view.weatherLayer==WeatherLayer::Currents) return;
    if(weatherDirty_ || lastGlobalStep_!=weather.steps() || lastWeatherLayer_!=view.weatherLayer || lastGlobalClouds_!=weather.cloudsEnabled()) {
        glNewList(weatherMap_,GL_COMPILE);
        glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);
        const auto emit=[&](Vec3 p) {
            const auto s=weather.sample(p);
            if(view.weatherLayer==WeatherLayer::Clouds) glColor4f(.88f,.94f,1,static_cast<float>(.84*(1-std::exp(-s.cloud*2))));
            else if(view.weatherLayer==WeatherLayer::Pressure) {
                const float t=static_cast<float>(clamp((s.pressure-94000)/10000,0.0,1.0));
                glColor4f(t,.25f+.45f*(1-std::abs(2*t-1)),1-t,.78f);
            } else {
                const float t=static_cast<float>(clamp(length(s.velocity)/70,0.0,1.0));
                glColor4f(std::min(1.0f,2*t),.35f+.5f*(1-t),1-t,.78f);
            }
            p=p*1.006;glVertex3d(p.x,p.y,p.z);
        };
        constexpr int nx=192,ny=96;
        for(int y=0;y<ny;++y) {
            glBegin(GL_TRIANGLE_STRIP);
            for(int x=0;x<=nx;++x) for(int dy:{1,0}) emit(direction(-pi/2+pi*(y+dy)/ny,-pi+tau*x/nx));
            glEnd();
        }
        glDepthMask(GL_TRUE);glDisable(GL_BLEND);glEndList();
        weatherDirty_=false;lastGlobalStep_=weather.steps();lastWeatherLayer_=view.weatherLayer;lastGlobalClouds_=weather.cloudsEnabled();
    }
    glCallList(weatherMap_);
    // Symbols mark systems; their screen radius is not the physical storm radius.
    glLineWidth(2);
    for(const auto& s:weather.storms()) if(s.deficit>1) {
        if(s.kind==StormKind::Hurricane) glColor3f(1,.57f,.16f);
        else if(s.kind==StormKind::Thunderstorm) glColor3f(.91f,.38f,1);
        else glColor3f(.25f,.94f,1);
        glBegin(GL_LINE_LOOP);
        for(int i=0;i<24;++i) {
            const double a=tau*i/24;const auto p=normalized(s.center+(east(s.center)*std::cos(a)+north(s.center)*std::sin(a))*.018)*1.012;
            glVertex3d(p.x,p.y,p.z);
        }
        glEnd();++stormMarkerCount_;
    }
    glLineWidth(1);
}
void Renderer::drawDistantTrees(const Explorer& explorer,const ViewState& view,Vec3 eye,bool wireframe) {
    if(treeCards_.empty()) return;
    DrawTimer timer{timings_.foliage};
    const auto local=[&](Vec3 p){return Vec3{dot(p,east_),dot(p,anchor_),dot(p,north_)};};
    const auto forward=local(explorer.forward()),up=local(explorer.up()),right=local(explorer.right());
    const auto screenUp=normalized(cross(right,forward));
    const ViewFrustum frustum(eye,forward,up,radians(72),static_cast<double>(view.width)/view.height,.25,400000);
    const auto fill=exposedColor(lighting_.ambient,exposure_);
    const double sun=.3+.55*std::max(0.,dot(keyLight_.direction,explorer.up()));
    const Vec3 light=wireframe ? Vec3{.18,.62,.72} : Vec3{fill.r+sun*keyLight_.color.r,fill.g+sun*keyLight_.color.g,fill.b+sun*keyLight_.color.b};
    if(view.width!=treeViewWidth_ || view.height!=treeViewHeight_ || length(eye-treeEye_)>.25 ||
       length(forward-treeForward_)>.0004 || length(up-treeUp_)>.0001 || length(light-treeLight_)>.002) {
        treeEye_=eye;treeForward_=forward;treeUp_=up;treeLight_=light;treeViewWidth_=view.width;treeViewHeight_=view.height;
        visibleTrees_.clear();treeVertices_.clear();
        for(std::size_t i=0;i<treeCards_.size();++i) {
            const auto& t=treeCards_[i];
            if(!frustum.outside(t.base+up*(t.height*.5),.55*std::hypot(t.width,t.height)))
                visibleTrees_.emplace_back(dot(t.base-eye,forward),i);
        }
        std::sort(visibleTrees_.rbegin(),visibleTrees_.rend());
        treeVertices_.reserve(visibleTrees_.size()*4);
        const double pixelAngle=2*std::tan(radians(36))/std::max(1,view.height);
        for(const auto& item:visibleTrees_) {
            const auto& t=treeCards_[item.second];
            const auto across=right*(.5*t.width),center=t.base+up*(.5*t.height);
            const double overhead=std::abs(dot(normalized(eye-center),up));
            const auto vertical=normalized(up*(1-overhead)+screenUp*overhead)*(.5*t.height);
            const double u=(t.tile%4)*.25,v=(t.tile/4)*.25,pad=.5/(treeTileSize*4);
            const auto channel=[](double c){return static_cast<unsigned char>(std::lround(clamp(c,0.,1.)*255));};
            const std::array color{channel(light.x*t.shade),channel(light.y*t.shade),channel(light.z*t.shade),channel(t.opacity)};
            const auto emit=[&](Vec3 p,double x,double y){treeVertices_.push_back({static_cast<float>(x),static_cast<float>(y),color,
                static_cast<float>(p.x),static_cast<float>(p.y),static_cast<float>(p.z)});};
            // Clip empty atlas margins before rasterization. Leave room for the mip filter.
            const auto& b=treeRegions_[t.tile];
            const double footprint=2*pixelAngle*std::max(0.,item.first);
            const double marginX=footprint/t.width+1./treeTileSize,marginY=footprint/t.height+1./treeTileSize;
            const double left=std::max(0.,b.left-marginX),rightEdge=std::min(1.,b.right+marginX);
            const double bottom=std::max(0.,b.bottom-marginY),top=std::min(1.,b.top+marginY);
            const auto corner=[&](double x,double y) {
                const double positionX=t.mirrored ? 1-x : x;
                emit(center+across*(2*positionX-1)+vertical*(2*y-1),u+pad+x*(.25-2*pad),v+pad+y*(.25-2*pad));
            };
            corner(left,bottom);corner(rightEdge,bottom);corner(rightEdge,top);corner(left,top);
        }
    }
    distantTreesDrawn_=treeVertices_.size()/4;
    if(treeVertices_.empty()) return;
    glPushAttrib(GL_ALL_ATTRIB_BITS);glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
    glDisable(GL_LIGHTING);glDisable(GL_CULL_FACE);glDisable(GL_POLYGON_OFFSET_FILL);
    glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,treeAtlas_);
    glEnable(GL_ALPHA_TEST);glAlphaFunc(GL_GREATER,.035f);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glInterleavedArrays(GL_T2F_C4UB_V3F,sizeof(TreeVertex),treeVertices_.data());
    glDrawArrays(GL_QUADS,0,static_cast<GLsizei>(treeVertices_.size()));
    glPopClientAttrib();glPopAttrib();
}
void Renderer::drawWeather(const World& world,const Explorer& explorer,const Simulation& simulation,const ViewState& view) {
    DrawTimer timer{timings_.weather};
    const auto& weather=simulation.weather;
    if(!weather.windEnabled()) return;
    const auto local=[&](Vec3 p) { return Vec3{dot(p,east_),dot(p,anchor_),dot(p,north_)}; };
    const Vec3 origin=anchor_*world.config().radius;
    const Vec3 eye=surfaceEye(explorer,world.config().radius);
    const Vec3 right=local(explorer.right()),up=local(normalized(cross(explorer.right(),explorer.forward())));
    const bool wire=view.surfaceStyle==SurfaceStyle::Wireframe;
    struct Sprite { Vec3 center; double distance,size,height; float alpha,shade; };
    std::vector<Sprite> sprites;
    if(weather.cloudsEnabled()) for(const auto& p:weather.clouds()) {
        const auto s=weather.sampleLocal(p.x,p.z);
        const double cloudWater=phenomena_.enabled && view.phenomenon!=Phenomenon::Natural ? phenomenaForcing_.cloudWater : s.cloudWater;
        if(!s.available || cloudWater<0.004) continue;
        const Vec3 center=weather.position(p.x,p.z,weather.layerAltitude()+p.height);
        const double depth=dot(center-eye,explorer.forward());
        if(depth < -p.size) continue;
        const double edge=localCloudWeight(std::hypot(p.x,p.z));
        const float alpha=static_cast<float>((1-std::exp(-cloudWater*7))*edge*0.72);
        if(alpha<0.005f) continue;
        sprites.push_back({local(center-origin),depth,p.size,p.size*.68,alpha,static_cast<float>(0.90+0.10*randomUnit(p.id+8))});
    }
    const auto forced=phenomena_.enabled && view.phenomenon!=Phenomenon::Natural ? std::optional<double>(phenomenaForcing_.cloudWater) : std::nullopt;
    distantClouds_.update(world,weather,simulation.global,forced);
    const double cloudTime=static_cast<double>(weather.steps())*Weather::fixedStep;
    const ViewFrustum frustum({},local(explorer.forward()),local(explorer.up()),radians(72),static_cast<double>(view.width)/view.height,.1,400000);
    for(const auto& bank:distantClouds_.banks()) {
        const double cycle=cloudTime/bank.lifetime+bank.phase,q=cycle-std::floor(cycle);
        const auto center=bank.position+bank.velocity*((q-.5)*bank.lifetime);
        const auto delta=center-eye;
        if(frustum.outside(local(delta),bank.width*1.5)) continue;
        const double apparent=mix(bank.thickness,bank.width*.75,std::abs(dot(normalized(delta),bank.up)));
        const auto alpha=static_cast<float>(bank.alpha*smoothstep(0,.10,q)*(1-smoothstep(.90,1,q)));
        if(alpha<.004f) continue;
        sprites.push_back({local(center-origin),dot(delta,explorer.forward()),bank.width,apparent,alpha,bank.shade});++distantCloudCount_;
    }
    std::sort(sprites.begin(),sprites.end(),[](const auto& a,const auto& b) { return a.distance>b.distance; });
    cloudCount_=sprites.size();
    glDisable(GL_LIGHTING); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    if(!wire) glEnable(GL_FOG);
    glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D,cloudTexture_);
    glBegin(GL_QUADS);
    const auto cloudColor=exposedColor(lighting_.cloudColor,exposure_);
    for(const auto& s:sprites) {
        if(wire) glColor4f(0.12f,0.46f,0.62f,s.alpha*0.70f);
        else glColor4f(cloudColor.r*s.shade,cloudColor.g*s.shade,cloudColor.b*s.shade,s.alpha);
        const Vec3 horizontal=right*s.size,vertical=up*s.height;
        const auto emit=[](Vec3 p,double u,double v) { glTexCoord2d(u,v); glVertex3d(p.x,p.y,p.z); };
        emit(s.center-horizontal-vertical,0,0); emit(s.center+horizontal-vertical,1,0);
        emit(s.center+horizontal+vertical,1,1); emit(s.center-horizontal+vertical,0,1);
    }
    glEnd(); glDisable(GL_TEXTURE_2D);
    const double flash=simulation.global.flash(explorer.up());
    if(flash>0) {
        glDisable(GL_FOG);glLineWidth(3);glColor4f(.82f,.88f,1,static_cast<float>(std::min(1.0,flash*2)));
        for(const auto& event:simulation.global.lightning()) {
            if(length(event.direction-explorer.up())*world.config().radius>25000) continue;
            const auto strike=event.direction;
            const double ground=world.surface(strike);glBegin(GL_LINE_STRIP);
            const auto tick=event.cycle;
            for(unsigned i=0;i<=18;++i) {
                const double height=3000*(1-static_cast<double>(i)/18),jitter=i==18 ? 0 : 110;
                const auto p=local(strike*(world.config().radius+ground+height)-origin+
                    east(strike)*((randomUnit(event.id+tick*31+i)-.5)*jitter)+north(strike)*((randomUnit(event.id+tick*31+i+91)-.5)*jitter));
                glVertex3d(p.x,p.y,p.z);if(i) ++lightningCount_;
            }
            glEnd();
        }
        glLineWidth(1);
    }
    if(view.windTracers) {
        glLineWidth(1.5f); glBegin(GL_LINES);
        for(const auto& p:weather.tracers()) {
            const auto s=weather.sampleLocal(p.x,p.z);
            const Vec3 worldPosition=weather.position(p.x,p.z,weather.groundAt(p.x,p.z)+p.height);
            const double distance=length(worldPosition-eye);
            const float alpha=static_cast<float>(0.75*(1-smoothstep(1000,1900,distance)));
            if(!s.available || alpha<=0) continue;
            const Vec3 head=local(worldPosition-origin);
            const Vec3 tail=head-local(s.velocity)*2.0;
            glColor4f(0.60f,0.88f,1.0f,alpha); glVertex3d(head.x,head.y,head.z);
            glColor4f(0.60f,0.88f,1.0f,0); glVertex3d(tail.x,tail.y,tail.z);
        }
        glEnd(); glLineWidth(1);
    }
    glDisable(GL_FOG); glDisable(GL_BLEND); glDepthMask(GL_TRUE);
}
void Renderer::drawDust(const World& world,const Explorer& explorer) {
    DrawTimer timer{timings_.phenomena};if(phenomena_.dust<.01) return;
    const auto particles=dustParticles(world.config(),explorer.up(),explorer.altitude()-phenomenaForcing_.aboveGround,phenomenaSeconds_,phenomenaForcing_.velocity,phenomena_.dust);
    const auto local=[&](Vec3 p) {const auto q=p-anchor_*world.config().radius;return Vec3{dot(q,east_),dot(q,anchor_),dot(q,north_)};};
    const auto vector=[&](Vec3 p) {return Vec3{dot(p,east_),dot(p,anchor_),dot(p,north_)};};
    const auto eye=surfaceEye(explorer,world.config().radius);
    const auto right=vector(explorer.right()),up=vector(normalized(cross(explorer.right(),explorer.forward())));
    const float light=static_cast<float>(.008+.9*exposedColor(lighting_.ambient,exposure_).g);
    glPushAttrib(GL_ALL_ATTRIB_BITS);glDisable(GL_LIGHTING);glDisable(GL_FOG);glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);
    glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,cloudTexture_);glBegin(GL_QUADS);
    for(const auto& p:particles) {
        if(dot(p.position-eye,explorer.forward())<1 || p.opacity<.001) continue;
        const auto center=local(p.position),horizontal=right*(p.radius*2),vertical=up*p.radius;
        glColor4f(.65f*light,.46f*light,.24f*light,static_cast<float>(p.opacity));
        const auto emit=[](Vec3 v,double u,double w){glTexCoord2d(u,w);glVertex3d(v.x,v.y,v.z);};
        emit(center-horizontal-vertical,0,0);emit(center+horizontal-vertical,1,0);
        emit(center+horizontal+vertical,1,1);emit(center-horizontal+vertical,0,1);++dustCount_;
    }
    glEnd();glPopAttrib();
}
void Renderer::text(float x,float y,const std::string& value,Color color,bool large) {
    glColor3f(color.r,color.g,color.b); glRasterPos2f(x,y);
    glListBase((large ? headingFont_ : font_)-32);
    glCallLists(static_cast<GLsizei>(value.size()),GL_UNSIGNED_BYTE,value.data());
}
void Renderer::drawCrosshair(const ViewState& view) {
    const float cx=static_cast<float>(view.width/2),cy=static_cast<float>(view.height/2);
    const float scale=clamp(std::round(static_cast<float>(view.height)/1000.f),1.f,3.f);
    const bool actor=surfaceHit_ && surfaceHit_->kind==SurfaceKind::Opponent;
    const Color ink{.018f,.035f,.043f},white{.97f,.99f,1.f},gold{1.f,.78f,.34f},mint{.54f,1.f,.83f};
    const auto accent=actor ? gold : mint;
    // Keep an open centre. The dark keyline works on snow as well as in caves.
    const auto bars=[&](float pad,Color color,float opacity) {
        const float gap=4*scale-pad,len=(actor ? 7 : 5)*scale+2*pad,h=scale+pad;
        rect(cx-gap-len,cy-h,len,2*h,color,opacity);rect(cx+gap,cy-h,len,2*h,color,opacity);
        rect(cx-h,cy-gap-len,2*h,len,color,opacity);rect(cx-h,cy+gap,2*h,len,color,opacity);
    };
    bars(scale,ink,.8f);bars(0,actor ? gold : white,.96f);
    if(!surfaceHit_) return;
    rect(cx-2*scale,cy-2*scale,4*scale,4*scale,ink,.85f);
    rect(cx-scale,cy-scale,2*scale,2*scale,accent,1.f);
    if(!view.surfaceInfo) return;
    const std::string label=std::string(surfaceName(surfaceHit_->kind))+"   "+fixed(surfaceHit_->distance,2)+" m";
    int width=0;
    for(unsigned char c:label) width+=fontWidths_[c-32];
    const float x=cx-static_cast<float>(width/2),y=cy+19*scale;
    rect(x-9,y,static_cast<float>(width)+18,22,ink,.79f);
    text(x,y+15,label,accent);
}
void Renderer::drawHud(const World& world,const Explorer& explorer,const Simulation& simulation,const ViewState& view) {
    const auto& weather=simulation.weather; const auto& water=simulation.water;
    glDisable(GL_DEPTH_TEST); glDisable(GL_LIGHTING); glDisable(GL_FOG);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0,view.width,view.height,0,-1,1);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    const Color white{0.88f,0.93f,0.91f}, muted{0.53f,0.65f,0.65f}, mint{0.55f,0.91f,0.73f}, panel{0.025f,0.055f,0.064f};
    const float w=static_cast<float>(view.width), h=static_cast<float>(view.height);
    if(!view.globe && !explorer.underwater() && !explorer.underground())
        rect(0,0,w,h,{.75f,.82f,1},static_cast<float>(simulation.global.flash(explorer.up())*.15));
    if(!view.globe && view.crosshair) drawCrosshair(view);
    if(!view.interfaceVisible) {glDisable(GL_BLEND);return;}
    rect(22,22,292,86,panel,0.9f); rect(22,22,3,86,mint);
    text(40,57,"PLANETLAB",white,true);
    text(41,80,"PROCEDURAL FIELD OBSERVATORY",muted);
    text(41,98,"SEED " + std::to_string(world.config().seed) + "  /  " + (view.globe ? "ORBIT" : "SURFACE"),mint);
    const auto localIce=liquidAt(world,&water,&simulation.motion,explorer.up()).ice;
    const bool geology=view.weatherLayer==WeatherLayer::Geology;
    std::optional<FieldGeology> field;
    const auto* cave=view.globe ? nullptr : explorer.nearbyCave();
    const auto nearLine=[&] {
        if(!cave || !cave->karst || explorer.flying) return false;
        auto p=cave->local(explorer.up());p.y=explorer.altitude()-Explorer::eyeHeight;
        if(std::hypot(p.x-cave->karst->shaft.x,p.z-cave->karst->shaft.z)>21) return false;
        const auto rope=shaftRope(*cave);return length(p-rope.at(rope.nearest(p)))<=3.5;
    };
    if(geology) {
        field=observeGeology(world,explorer,water,view);
        const auto& t=field->column.tectonics;
        rect(22,120,292,111,panel,.92f);
        text(40,143,std::string(view.globe ? "CENTRE / " : "")+"PLATE "+std::to_string(t.plate)+" / "+std::string(boundaryName(t.boundary)),mint);
        text(40,165,std::string(crustName(t.crust))+" crust   "+fixed(t.thickness/1000,1)+" km",white);
        text(40,187,"BEDROCK   "+std::string(rockName(field->column.rockAt(field->observationElevation).rock)),white);
        text(40,213,"Plate speed "+fixed(length(t.velocity),1)+" cm/yr",muted);
    } else if(explorer.onCaveRope() || nearLine()) {
        rect(22,120,292,111,panel,.90f);
        text(40,143,"KARST / VERTICAL SHAFT",mint);
        text(40,166,explorer.onCaveRope() ? "LEFT ALT descend / SPACE ascend" : "K attach to the shaft line",white);
        text(40,189,explorer.onCaveRope() ? "K release the line" : "L headlamp",white);
    } else if(explorer.underground()) {
        rect(22,120,292,111,panel,0.88f);
        text(40,143,"UNDERGROUND / KARST",mint);
        text(40,165,"L headlamp: "+std::string(view.headlamp ? "ON" : "OFF"),white);
        if(cave) {
            const auto column=cave->passage(explorer.up());
            text(40,187,"CEILING "+fixed(column.ceiling-explorer.altitude(),1)+" m above eye",white);
        }
    } else if(explorer.underwater()) {
        const auto liquid=liquidAt(world,&water,&simulation.motion,explorer.up());
        const double depth=std::max(0.0,liquid.level-explorer.altitude());
        const double pressure=waterPressure(world.sample(explorer.up(),view.seconds).pressure,depth,liquid.ocean,world.config().gravity);
        rect(22,120,292,111,panel,0.88f);
        text(40,143,"UNDERWATER / SWIMMING",mint);
        text(40,165,"DEPTH "+fixed(depth,1)+" m   "+fixed(pressure/100000,2)+" bar",white);
        text(40,187,"BOTTOM "+fixed(explorer.altitude()-liquid.bed,1)+" m below eye",white);
        text(40,215,"SPACE up / LEFT ALT dive / WASD swim",muted);
    } else if(water.iceEnabled() && (localIce.cover>.001 || water.iceExperiment()!=IceExperiment::Natural)) {
        rect(22,120,292,111,panel,.88f);
        text(40,143,"ICE / "+std::string(iceExperimentName(water.iceExperiment())),mint);
        text(40,165,"LOCAL "+fixed(localIce.thickness*100,1)+" cm / "+(localIce.supports ? "SOLID" : "THIN / OPEN"),white);
    } else if(water.snow.enabled() && (water.snow.sample(explorer.up()).depth>.01 || water.snow.experiment()!=SnowExperiment::Natural)) {
        const auto pack=water.snow.sample(explorer.up());const auto a=water.snow.atmosphere(world,weather,explorer.up(),pack.bed);
        rect(22,120,292,111,panel,.88f);
        text(40,143,"SNOW / "+std::string(snowExperimentName(water.snow.experiment())),mint);
        text(40,165,"PACK "+fixed(pack.depth,2)+" m  SWE "+fixed(pack.swe*1000,0)+" mm",white);
        text(40,187,"AIR "+fixed(a.forcing.temperature-273.15,1)+" C  FALL "+fixed(a.fallingMmH,1)+" mm/h",white);
        text(40,215,"WIND "+fixed(std::hypot(a.forcing.wind.east,a.forcing.wind.north),0)+" m/s  VIS "+
            (a.visibility<1000 ? fixed(a.visibility,0)+" m" : fixed(a.visibility/1000,1)+" km"),muted);
    } else if(weather.windEnabled()) {
        const auto air=weather.sample(explorer.up());
        const auto synoptic=simulation.global.sample(explorer.up());
        rect(22,120,292,111,panel,0.88f);
        text(40,143,synoptic.available && synoptic.severity>.15 ? std::string(stormName(synoptic.kind)) : "LOCAL WEATHER / "+fixed(weather.layerAltitude()/1000,1)+" km ASL",mint);
        text(40,165,"WIND "+fixed(length(air.velocity))+" m/s  E "+fixed(air.wind.east)+" N "+fixed(air.wind.north),white);
        text(40,187,weather.cloudsEnabled() ? "RH "+fixed(air.humidity*100,0)+"%  CLOUD "+fixed(air.cloudWater,2)+" kg/m2" : "MOISTURE / CLOUDS DISABLED",white);
        text(40,215,synoptic.available ? "SLP "+fixed(synoptic.pressure/100,0)+" hPa  RAIN "+fixed(air.rainRate*3600,1)+" mm/h" :
            (simulation.motion.windExperiment() ? "WATER WIND "+fixed(*simulation.motion.windExperiment(),0)+" m/s [EXPERIMENT]" : "WIND TRACERS: "+std::string(view.windTracers ? "ON" : "OFF")),muted);
    }
    const auto liquid=liquidAt(world,&water,&simulation.motion,explorer.up());
    const auto river=world.modules().enabled(Module::Rivers) ? world.waterNetwork()->sample(explorer.up()) : RiverSample{};
    if(field) {
        rect(22,238,292,120,panel,.92f);
        if(view.globe) {
            text(40,259,"CRUST AND PLATE MOTION",mint);
            text(40,280,"Thin crust (blue) / thick (ochre)",white);
            int i=0;
            for(auto b:{PlateBoundary::Convergent,PlateBoundary::Divergent,PlateBoundary::Transform}) {
                const float y=291+19.f*static_cast<float>(i++);rect(40,y,13,5,boundaryColor(b),1);
                text(61,y+6,std::string(boundaryName(b)),white);
            }
        } else {
            text(40,259,"ROCK PROFILE / UPPER 160 m",mint);
            for(int i=0;i<40;++i) rect(40,267+2.f*static_cast<float>(i),32,2,field->column.rockAt(field->observationElevation-4*i-2).color,1);
            for(int i=0;i<3;++i) text(85,280+31.f*static_cast<float>(i),std::to_string(i*80)+" m   "+std::string(rockName(field->column.rockAt(field->observationElevation-i*80).rock)),white);
        }
    } else if(view.globe) {
        rect(22,238,292,120,panel,.90f);
        text(40,259,"PLANET MAP / "+std::string(weatherLayerName(view.weatherLayer)),mint);
        const bool waterLayer=view.weatherLayer==WeatherLayer::Rivers || view.weatherLayer==WeatherLayer::Currents;
        text(40,280,waterLayer ? "REFERENCE CLIMATE / STEADY FLOW" : simulation.global.enabled() ? "GLOBAL +"+fixed(simulation.global.elapsed()/3600,2)+" h / 5 degree grid" : "GLOBAL WEATHER DISABLED",white);
        text(40,301,view.weatherLayer==WeatherLayer::Pressure ? "BLUE 940 -- RED 1040 hPa [SLP]" :
            (view.weatherLayer==WeatherLayer::Wind ? "BLUE 0 -- RED 70 m/s [10 m]" : waterLayer ? "CYAN: rivers / current direction" : "WHITE: column cloud / subgrid"),white);
        text(40,323,waterLayer ? "TAB return to surface" : "CYAN cyclone / ORANGE tropical",white);
    } else if(view.faunaInfo) {
        rect(22,241,292,117,panel,.88f);
        auto deer=simulation.fauna.visible(explorer.up());
        std::sort(deer.begin(),deer.end(),[&](const auto& a,const auto& b){return length(a.up-explorer.up())<length(b.up-explorer.up());});
        text(40,264,"DEER / "+std::to_string(deer.size())+" nearby",mint);
        if(!deer.empty()) {
            const auto& d=deer.front();unsigned group=0;for(const auto& herd:simulation.fauna.herds()) if(herd.habitat.id==d.herd) group=static_cast<unsigned>(herd.members.size());
            text(40,287,"HERD "+std::to_string(group)+" / "+std::string(deerActivityName(d.activity)),white);
            text(40,310,fixed(length(d.up-explorer.up())*world.config().radius,0)+" m away  "+fixed(d.speed,1)+" m/s",muted);
        } else text(40,289,"No deer in view range",muted);
    } else if(view.floraInfo) {
        rect(22,238,292,120,panel,.90f);
        text(40,259,"FLORA / nearest; "+std::to_string(plantSpeciesCount_)+" kinds",mint);
        if(focusPlant_) {
            const auto& p=*focusPlant_;
            text(40,280,std::string(plantTraits(p.species).name)+" / "+std::string(stageName(p.plant.stage)),white);
            text(40,301,"AGE "+fixed(p.plant.ageDays/365.25,2)+" y  HEIGHT "+fixed(p.height,2)+" m",white);
            text(40,323,std::string(flowerPhaseName(p.flowers.phase))+" / "+std::to_string(floweringCount_)+" in bloom",white);
        } else text(40,284,"No visible plants nearby",muted);
        text(40,346,"BIO +"+fixed(simulation.flora.days(),1)+"d  GROWTH "+(simulation.flora.rate()==1 ? "1x" : fixed(simulation.flora.rate()/86400,0)+"d/s"),muted);
    } else if(river.channel) {
        rect(22,238,292,120,panel,.90f);
        text(40,261,"RIVER / REFERENCE RUNOFF",mint);
        text(40,283,"WIDTH "+fixed(river.width,1)+" m  Q "+fixed(river.discharge,1)+" m3/s",white);
        text(40,305,"DEPTH "+fixed(river.depth,2)+" m  FLOW "+fixed(river.speed,2)+" m/s",white);
    } else if(liquid.ocean) {
        rect(22,238,292,120,panel,0.90f);
        text(40,261,"OCEAN / WIND AND WAVES",mint);
        text(40,283,"HS "+fixed(simulation.motion.significantHeight(),2)+" m   FLOW "+fixed(length(liquid.current),3)+" m/s",white);
        text(40,305,"WIND10 "+fixed(length(simulation.motion.forcingWind()),1)+" m/s "+(simulation.motion.windExperiment() ? "[EXPERIMENT]" : "[ESTIMATE]"),white);
    } else if(water.enabled() && water.sample(explorer.up()).available) {
        const auto ground=water.sample(explorer.up());
        rect(22,238,292,120,panel,0.90f);
        text(40,261,"SURFACE WATER / 4 m CELLS",mint);
        text(40,283,"DEPTH "+fixed(ground.depth*100,1)+" cm  FLOW "+fixed(std::hypot(ground.velocity.east,ground.velocity.north),2)+" m/s",white);
        text(40,305,"SOIL "+fixed(ground.saturation*100,0)+"%  BED "+fixed(ground.bedChange*1000,2)+" mm",white);
        text(40,327,"RAIN "+fixed(weather.sample(explorer.up()).rainRate*3600+simulation.rainExperiment(),1)+" mm/h "+
            (simulation.rainExperiment()>0 ? "[EXPERIMENT]" : "[CLOUDS]"),white);
        text(40,351,"CURRENT TRACERS: "+std::string(view.waterTracers ? "ON" : "OFF"),muted);
    }
    rect(w-288,22,266,57,panel,0.9f);
    text(w-272,45,"DAY " + fixed(view.seconds/86400,2) + "  |  " + (view.paused ? "PAUSED" : fixed(view.timeScale,0)+"x"),white);
    text(w-272,66,"R " + fixed(world.config().radius/1000,0) + " km   " + fixed(view.fps,0) + " fps",muted);
    const auto sample=world.sample(explorer.up(),view.seconds);
    rect(22,h-242,292,174,panel,0.88f);
    text(40,h-217,std::string(landformName(sample.landform))+" / TELEMETRY",mint);
    text(40,h-192,"LAT " + fixed(degrees(latitude(explorer.up())),3) + "  LON " + fixed(degrees(longitude(explorer.up())),3),white);
    if(explorer.underground()) {
        const auto site=world.caveSite(explorer.up());
        if(site) text(40,h-170,"FLOOR  "+fixed(site->column(explorer.up()).floor,1)+" m   Limestone",white);
    } else text(40,h-170,"GROUND  " + fixed(water.ground(world,explorer.up()),0) + " m   " + std::string(biomeName(sample.biome)),white);
    text(40,h-148,"EYE     " + fixed(explorer.altitude(),1) + " m ASL",white);
    if(world.modules().enabled(Module::Atmosphere)) {
        text(40,h-126,"SURFACE " + fixed(sample.temperature-273.15,1) + " C   " + fixed(sample.pressure/100,0) + " hPa",white);
        text(40,h-104,"AIR     " + fixed(sample.density,3) + " kg/m3",muted);
    } else text(40,h-126,"ATMOSPHERE DISABLED",muted);
    text(40,h-82,"RAIN    " + (world.modules().enabled(Module::Climate) ? fixed(sample.precipitation,0)+" mm/y (estimate)" : "--"),muted);
    rect(w-288,85,266,318,panel,0.90f);
    text(w-272,106,"SIMULATION MODULES",mint);
    for(unsigned i=0;i<moduleCount;++i) {
        const auto m=static_cast<Module>(i);
        const bool on=world.modules().enabled(m);
        const float y=128+12*static_cast<float>(i);
        text(w-272,y,std::string(moduleNames[i]),on?white:muted);
        text(w-90,y,on ? "ON" : (world.modules().requested(m) ? "WAIT" : "OFF"),on?mint:muted);
    }
    text(w-272,398,"BASE SPHERE  /  ALWAYS ACTIVE",muted);
    rect(22,h-51,w-44,29,panel,0.9f);
    text(35,h-31,view.globe ? "RMB drag: rotate   LMB: travel   TAB surface   ESC pause   ALT+Z interface" :
        std::string(view.captured ? "MOUSE look" : "CLICK to look") + "   WASD move   F4 flight   TAB globe   ESC pause   ALT+Z interface",white);
    if(view.help) {
        rect(w-358,h-253,336,186,panel,0.9f);
        text(w-340,h-229,explorer.flying ? "FLIGHT / "+fixed(explorer.flightSpeed,0)+" m/s" : (explorer.swimming() ? "SWIM / 1.6 m/s + CURRENT" : "WALK / 2.5 m/s"),mint);
        text(w-340,h-206,"LEFT SHIFT faster   SPACE jump / up",white);
        text(w-340,h-185,!view.globe && explorer.handsFree() ?
            (view.hands==HandMode::Lowered ? "1 hands   2 sword   F raise" : "1 hands   2 sword   F lower") : "LEFT ALT dive / descend",white);
        text(w-340,h-164,!view.globe && view.hands==HandMode::Sword ?
            "LMB slash / hold thrust   RMB block" : "F2 slower   F3 faster   F4 flight",white);
        text(w-340,h-143,!view.globe && explorer.handsFree() ?
            "F5 save   F8 opponent   F9 load" : "F5 quick save   F9 quick load",white);
        text(w-340,h-122,"L headlamp   K shaft line",white);
        text(w-340,h-101,"TAB globe   ESC pause menu",muted);
        text(w-340,h-80,"H hints   ALT+Z interface",mint);
    }
    if(!view.globe) text(w/2-50,38,"AZ " + fixed(std::fmod(degrees(explorer.heading())+360,360),0) + " deg",white);
    if(view.globe && geology) {
        const float cx=w/2,cy=h/2;
        rect(cx-7,cy,5,1,white,0.7f); rect(cx+3,cy,5,1,white,0.7f);
        rect(cx,cy-7,1,5,white,0.7f); rect(cx,cy+3,1,5,white,0.7f);
    }
    text(w/2-80,60,!world.modules().enabled(Module::Sound) ? "SOUND OFF" :
        (!view.audioAvailable ? "SOUND / NO DEVICE" : "SOUND "+fixed(view.volume*100,0)+"%"),muted);
    if(view.shadowsEnabled && !shadowSupport()) text(w/2-115,80,"SHADOWS: NO STENCIL BUFFER",muted);
    if(!view.globe && view.phenomenon!=Phenomenon::Natural) text(w/2-115,100,"ATMOSPHERE DEMO / "+std::string(phenomenonName(view.phenomenon)),mint);
    if(!view.notice.empty()) text(w/2-150,145,view.notice,mint);
    if(phenomena_.visibility<10000) text(w/2-95,120,"VISIBILITY "+fixed(phenomena_.visibility,0)+" m",muted);
    glDisable(GL_BLEND);
}
bool globeHudHit(const ViewState& view,int x,int y) {
    if(!view.interfaceVisible) return false;
    const auto inside=[&](int left,int top,int width,int height) {return x>=left && x<left+width && y>=top && y<top+height;};
    return inside(22,22,292,86) || inside(22,120,292,238) || inside(22,view.height-242,292,174) ||
        inside(view.width-288,22,266,58) || inside(view.width-288,85,266,301) ||
        inside(view.width/2-90,45,180,20) ||
        inside(22,view.height-51,view.width-44,29) || (view.help && inside(view.width-358,view.height-253,336,186));
}
void Renderer::capture(const std::filesystem::path& path,int width,int height) const {
    std::vector<unsigned char> pixels(static_cast<std::size_t>(width*height*3));
    glPixelStorei(GL_PACK_ALIGNMENT,1); glReadBuffer(GL_BACK);
    glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
    std::ofstream out(path,std::ios::binary);
    if(!out) throw std::runtime_error("Cannot open screenshot");
    out << "P6\n" << width << ' ' << height << "\n255\n";
    for(int y=height-1;y>=0;--y) out.write(reinterpret_cast<const char*>(pixels.data()+static_cast<std::size_t>(y*width*3)),width*3);
    if(!out) throw std::runtime_error("Cannot write screenshot");
}
} // namespace planet
