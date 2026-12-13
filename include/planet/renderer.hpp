#pragma once
#include "planet/navigation.hpp"
#include "planet/precipitation.hpp"
#include "planet/hydrology.hpp"
#include "planet/globe_camera.hpp"
#include "planet/lighting.hpp"
#include "planet/distant_clouds.hpp"
#include "planet/shadows.hpp"
#include "planet/rivers.hpp"
#include "planet/tree_impostors.hpp"
#include "planet/phenomena.hpp"
#include "planet/win32_tone.hpp"
#include "planet/win32_materials.hpp"
#include "planet/win32_grass.hpp"
#include "planet/win32_explorer.hpp"
#include "planet/win32_foliage.hpp"
#include "planet/win32_water.hpp"
#include "planet/water_view.hpp"
#include "planet/surface_pick.hpp"
#include <windows.h>
#include <GL/gl.h>
#include <filesystem>
#include <string>
#include <future>
#include <unordered_map>

namespace planet {
enum class SurfaceStyle { Natural, Grid, Wireframe };
inline const char* surfaceStyleName(SurfaceStyle style) {
    switch(style) {
        case SurfaceStyle::Grid: return "grid";
        case SurfaceStyle::Wireframe: return "wireframe";
        default: return "natural";
    }
}
struct ViewState {
    int width=1280, height=800;
    double seconds=79*86400.0, timeScale=1, fps=0;
    double frameSeconds=0,realSeconds=0;
    bool globe=false, help=true, captured=false, paused=false;
    HandMode hands=HandMode::Lowered;
    SwordMotion swordMotion{};
    // Flow markers are opt-in diagnostics; ordinary exploration starts clean.
    bool windTracers=false,waterTracers=false,headlamp=true;
    bool floraInfo=true,faunaInfo=false;
    SurfaceStyle surfaceStyle=SurfaceStyle::Natural;
    WeatherLayer weatherLayer=WeatherLayer::Clouds;
    double volume=.55;
    bool audioAvailable=false;
    bool interfaceVisible=true;
    bool crosshair=true,surfaceInfo=false;
    bool skyEnabled=true,shadowsEnabled=true,causticsEnabled=true,foliageEnabled=true;
    unsigned gamma=100,brightness=100;
    std::string notice;
    Phenomenon phenomenon=Phenomenon::Natural;
    double phenomenonEpoch=0;
    GlobeCamera globeCamera;
};
struct FieldGeology {
    GeologyColumn column;
    double observationElevation;
};
FieldGeology observeGeology(const World& world,const Explorer& explorer,const Hydrology& water,const ViewState& view);
bool globeHudHit(const ViewState& view,int x,int y);
struct RenderTimings {
    double terrain=0,plants=0,shadowBuild=0,shadows=0,water=0,rivers=0,weather=0,sky=0,fauna=0,snow=0,phenomena=0,grass=0,optics=0,foliage=0;
};
class Renderer {
public:
    explicit Renderer(HDC dc,bool proceduralMaterials=true,bool grassShaders=true,bool foliageShaders=true);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    void clockChanged() {++terrainEpoch_;globeDirty_=true;weatherDirty_=true;waterMapDirty_=true;}
    void invalidate() {explorerPainter_.reset();opponentPainter_.reset();distantClouds_.invalidate(); dirty_=true;globeDirty_=true;weatherDirty_=true;waterMapDirty_=true;materials_.invalidate();waterSurface_.invalidate();grassField_.clear();foliageField_.clear();grassActors_.clear();grassPlayer_.reset();grassWindShort_={};grassWindTall_={};++terrainEpoch_; }
    void draw(const World& world, const Explorer& explorer, const Simulation& simulation,const ViewState& view,const LiquidSample& liquid);
    void capture(const std::filesystem::path& path, int width, int height) const;
    std::string device() const;
    std::size_t detailCount() const { return detailCount_; }
    const ExplorerPainter& explorerPainter() const {return explorerPainter_;}
    const ExplorerPainter& opponentPainter() const {return opponentPainter_;}
    const std::optional<SurfaceHit>& surfaceHit() const {return surfaceHit_;}
    std::size_t distantTreeCount() const {return distantTreesDrawn_;}
    std::size_t distantCloudCount() const {return distantCloudCount_;}
    std::size_t horizonTriangles() const {return horizonTriangles_;}
    std::size_t cloudCount() const { return cloudCount_; }
    std::size_t waterCount() const { return waterCount_; }
    std::size_t caveCount() const { return caveCount_; }
    std::size_t plantCount() const { return plantCount_; }
    std::size_t marineCount() const { return marineCount_; }
    std::size_t freshwaterCount() const {return freshwaterCount_;}
    std::size_t plantSpeciesCount() const { return plantSpeciesCount_; }
    double plantHeightSum() const { return plantHeightSum_; }
    double maximumPlantHeight() const {return maximumPlantHeight_;}
    std::size_t treeCount() const {return treeCount_;}
    std::size_t lianaHosts() const {return lianaHosts_;}
    std::size_t floweringCount() const { return floweringCount_; }
    std::size_t buddingCount() const { return buddingCount_; }
    std::size_t seedHeadCount() const { return seedHeadCount_; }
    std::size_t rainCount() const { return rainCount_; }
    std::size_t lightningCount() const { return lightningCount_; }
    std::size_t stormMarkerCount() const { return stormMarkerCount_; }
    std::size_t starCount() const { return starCount_; }
    std::size_t shadowCount() const { return shadowCount_; }
    bool shadowSupport() const { return stencilBits_>=8; }
    bool shadowsUsed() const { return shadowsUsed_; }
    double eyeGain() const {return exposure_;}
    double meteredLux() const {return meterLux_;}
    const Lighting& illumination() const { return lighting_; }
    std::size_t mappedMajorRivers() const {return mappedMajorRivers_;}
    std::size_t riverTriangles() const { return riverTriangles_; }
    std::uint64_t waterSurfaceRebuilds() const {return waterSurface_.rebuilds();}
    std::size_t waterShadedVertices() const {return waterShadedVertices_;}
    std::size_t riverShadedVertices() const {return riverShadedVertices_;}
    const RenderTimings& timings() const { return timings_; }
    std::uint64_t terrainJobs() const {return terrainJobs_;}
    std::uint64_t terrainUploads() const {return terrainUploads_;}
    std::uint64_t terrainDiscarded() const {return terrainDiscarded_;}
    std::uint64_t shadowJobs() const {return shadowJobs_;}
    std::uint64_t shadowUploads() const {return shadowUploads_;}
    double surfaceSpacing() const {return terrainStep_;}
    std::size_t deerCount() const {return deerCount_;}
    std::size_t snowCount() const {return snowCount_;}
    std::size_t coarseSnowCount() const {return coarseSnowCount_;}
    std::size_t blowingSnowCount() const {return blowingSnowCount_;}
    const char* toneBackend() const {return tone_.backend();}
    const char* materialBackend() const {return materials_.backend();}
    const char* iceBackend() const {return waterEffects_.backend();}
    std::uint64_t causticUpdates() const {return materials_.causticUpdates();}
    bool causticsActive() const {return materials_.causticsActive();}
    const GrassRenderer& grassRenderer() const {return grassPainter_;}
    const GrassField& grassField() const {return grassField_;}
    double grassWindBend() const {return length(grassWindTall_.bend);}
    const FoliageRenderer& foliageRenderer() const {return foliagePainter_;}
    const FoliageField& foliageField() const {return foliageField_;}
    const PhenomenaState& phenomena() const {return phenomena_;}
    std::size_t opticalTriangles() const {return opticalTriangles_;}
    std::size_t dustCount() const {return dustCount_;}
private:
    RenderTimings timings_;
    PickMesh terrainPicks_,objectPicks_;
    SurfaceRay surfaceRay_;
    std::optional<SurfaceHit> surfaceHit_;
    std::array<int,96> fontWidths_{};
    ToneMapper tone_;
    TerrainMaterials materials_;
    GrassRenderer grassPainter_;
    FoliageRenderer foliagePainter_;
    FoliageField foliageField_;
    GrassField grassField_;
    GrassSpring grassWindShort_,grassWindTall_;
    GrassDraw grassDraw_;
    std::vector<GrassRoot> grassRoots_;
    std::optional<Vec3> grassPlayer_;
    std::unordered_map<std::uint64_t,Vec3> grassActors_;
    bool grassGroundDirty_=true;
    void prepareGrass(const World& world,const Explorer& explorer,const Simulation& simulation,const ViewState& view,double speed,Vec3 eye);
    void buildTerrain(const World& world,const Explorer& explorer,const Hydrology& water,double seconds,const Flora& flora);
    void uploadTerrain(TerrainMesh mesh);
    void adoptTerrain(TerrainMesh mesh);
    struct SceneMesh {TerrainMesh terrain;PlantMesh plants;GrassMesh grass;Flora flora;Vec3 sun;std::vector<Triangle> shadows;bool hasShadows=false;};
    struct MeshUpload {SceneMesh scene;GLuint lists=0;std::array<std::size_t,8> chunks{};std::size_t next=0;std::uint64_t epoch=0;};
    void beginUpload(SceneMesh scene);
    void advanceUpload(const Flora& flora);
    void discardUpload();
    void buildGlobe(const World& world,double seconds);
    void drawGeologyGlobe(const World& world);
    void buildObjects(const World& world,const Flora& flora);
    void adoptObjects(PlantMesh mesh,const Flora& flora,GLuint staticFirst,GLuint movingFirst,GLuint stoneFirst);
    void drawSky(const World& world,const Explorer& explorer,const ViewState& view);
    void drawAtmosphericSky(const World& world,const Explorer& explorer,const ViewState& view);
    void drawDust(const World& world,const Explorer& explorer);
    void drawShadows(Vec3 sun,bool textured);
    void discardSunUpload();
    void prepareFauna(const World& world,const Explorer& explorer,const Fauna& fauna,bool shadows,Vec3 sun);
    void emitFauna();
    void drawWeather(const World& world,const Explorer& explorer,const Simulation& simulation,const ViewState& view);
    void initPrecipitationTexture();
    void drawPrecipitation(const World& world,const Explorer& explorer,const Simulation& simulation,const ViewState& view,
                           Vec3 eye,const SnowAtmosphere& snowAir);
    void drawGlobalWeather(const GlobalWeather& weather,const ViewState& view);
    void drawWater(const World& world,const Explorer& explorer,const Simulation& simulation,const ViewState& view,double daylight);
    void drawRivers(const World& world,const Explorer& explorer,const Simulation& simulation,const ViewState& view,double daylight);
    void drawGlobalWater(const World& world,const ViewState& view);
    void drawHud(const World& world,const Explorer& explorer,const Simulation& simulation,const ViewState& view);
    void drawCrosshair(const ViewState& view);
    void text(float x,float y,const std::string& value,Color color,bool large=false);
    GLuint terrainGrid_=0, globe_=0, font_=0, headingFont_=0, detailTexture_=0;
    GLuint caves_=0,grass_=0,localPlantLists_=0;
    GLsizei localPlantListCount_=0;
    std::size_t caveCount_=0;
    std::size_t detailCount_=0;
    std::vector<PlantSite> objectSites_;
    std::optional<SurfaceObject> focusPlant_;
    std::size_t plantCount_=0,marineCount_=0,freshwaterCount_=0,plantSpeciesCount_=0;
    std::size_t floweringCount_=0,buddingCount_=0,seedHeadCount_=0;
    std::size_t treeCount_=0,lianaHosts_=0;
    double maximumPlantHeight_=0;
    double plantHeightSum_=0,lastFloraDay_=-1e30,lastFloraCalendar_=-1e30;
    bool lastYoung_=false;
    std::vector<TreeCard> treeCards_;
    std::shared_ptr<const DistantTreeCatalogue> treeCatalogue_;
    std::vector<std::pair<double,std::size_t>> visibleTrees_;
    struct TreeVertex {float u,v;std::array<unsigned char,4> color;float x,y,z;};
    std::vector<TreeVertex> treeVertices_;
    Vec3 treeEye_{},treeForward_{},treeUp_{},treeLight_{};
    int treeViewWidth_=0,treeViewHeight_=0;
    TreeSpriteRegions treeRegions_;
    GLuint treeAtlas_=0;
    std::size_t distantTreesDrawn_=0;
    void drawDistantTrees(const Explorer& explorer,const ViewState& view,Vec3 eye,bool wireframe);
    DistantClouds distantClouds_;
    std::size_t distantCloudCount_=0,horizonTriangles_=0;
    GLuint cloudTexture_=0,precipitationTexture_=0;
    std::vector<RainDrop> rainDrops_;
    struct ParticleVertex {float u,v;std::array<unsigned char,4> color;float x,y,z;};
    std::vector<ParticleVertex> particleVertices_;
    std::size_t cloudCount_=0;
    std::vector<SurfaceWaterVertex> waterVertices_;
    std::vector<std::array<std::size_t,3>> waterTriangles_;
    struct WaterDrawVertex { Vec3 position; Color color; float alpha; double depth; std::array<float,4> optics{}; float whitecap=0,roughness=0,previousDepth=0; };
    std::vector<WaterDrawVertex> waterFrame_;
    std::vector<GLuint> waterDraw_,waterOpticalDraw_;
    struct WetSandVertex {Vec3 bed;float alpha;};
    std::vector<WetSandVertex> wetSand_;
    WaterSurfaceCache waterSurface_;
    WaterEffects waterEffects_;
    std::vector<std::size_t> waterActiveTriangles_;
    std::vector<std::pair<float,std::size_t>> stormDrawOrder_;
    std::vector<GLuint> waterVertexIndex_;
    std::vector<unsigned char> waterOutside_;
    std::size_t waterCount_=0,waterShadedVertices_=0,riverShadedVertices_=0;
    std::uint64_t waterRevision_=0,waterSteps_=0,snowRevision_=0;
    Vec3 anchor_{1,0,0}, east_{0,0,1}, north_{0,1,0};
    double lastTerrainTime_=-1e30, lastGlobeTime_=-1e30;
    GLuint geologyGlobe_=0;
    std::optional<Config> geologyConfig_;
    double terrainStep_=2, terrainEyeHeight_=0;
    CanopyCover canopy_;
    FootingSurface footing_;
    ExplorerPainter explorerPainter_;
    ExplorerPainter opponentPainter_{BodyStyle::Opponent};
    double canopyAge_=0;
    bool canopyYoung_=false,canopySites_=false;
    bool dirty_=true, globeDirty_=true;
    std::future<SceneMesh> terrainJob_;
    std::optional<MeshUpload> meshUpload_;
    std::vector<TerrainBatch> terrainBatches_;
    std::vector<GLuint> visibleTerrain_;
    GLuint terrainChunks_=0;
    GLsizei terrainChunksCount_=0;
    std::uint64_t terrainEpoch_=0,terrainJobEpoch_=0;
    std::uint64_t terrainJobs_=0,terrainUploads_=0,terrainDiscarded_=0;
    Vec3 previousObserver_{};
    double flightDetailStep_=2;
    GLuint weatherMap_=0;
    std::uint64_t lastGlobalStep_=0;
    WeatherLayer lastWeatherLayer_=WeatherLayer::Off;
    bool weatherDirty_=true,lastGlobalClouds_=true;
    std::size_t rainCount_=0,lightningCount_=0,stormMarkerCount_=0;
    Lighting lighting_;
    SkyTable skyTable_;
    EyeAdaptation eye_;
    DirectLight keyLight_{};
    double exposure_=1,meterLux_=0;
    Color skyAt(Vec3 direction) const {return exposedColor(skyTable_.sample(lighting_,direction),exposure_);}
    void drawMoon(bool globe);
    PhenomenaState phenomena_;
    PhenomenaForcing phenomenaForcing_;
    double phenomenaSeconds_=0;
    std::size_t opticalTriangles_=0,dustCount_=0;
    std::vector<Star> stars_;
    std::uint64_t starSeed_=0;
    std::vector<Triangle> terrainCasters_,objectCasters_;
    std::vector<MeshFace> deerFaces_;
    std::vector<Triangle> deerShadows_;
    std::size_t deerCount_=0;
    std::size_t snowCount_=0,coarseSnowCount_=0,blowingSnowCount_=0;
    GLuint shadows_=0;
    Vec3 shadowSun_{};
    bool shadowDirty_=true,shadowsUsed_=false,stencilWrap_=false;
    using StencilOpSeparate=void(APIENTRY*)(GLenum,GLenum,GLenum,GLenum);
    StencilOpSeparate stencilOpSeparate_=nullptr;
    GLint stencilBits_=0;
    std::size_t starCount_=0,shadowCount_=0;
    struct SunShadow {Vec3 sun;std::vector<Triangle> volume;std::uint64_t revision=0;};
    struct SunUpload {SunShadow shadow;GLuint lists=0;std::size_t chunks=0,next=0;};
    std::future<SunShadow> sunJob_;
    std::optional<SunUpload> sunUpload_;
    GLuint sunChunks_=0;
    GLsizei sunChunksCount_=0;
    std::uint64_t shadowRevision_=0,shadowJobs_=0,shadowUploads_=0;
    std::vector<std::pair<std::size_t,std::size_t>> riverSegments_;
    std::vector<RiverStrip> riverStrips_;
    std::size_t riverTriangles_=0;
    GLuint waterMap_=0,riverTexture_=0,majorRiverMap_=0;
    std::shared_ptr<const RiverNetwork> majorRiverAtlas_;
    std::size_t mappedMajorRivers_=0;
    bool waterMapDirty_=true;
    WeatherLayer waterMapLayer_=WeatherLayer::Off;
};
} // namespace planet
