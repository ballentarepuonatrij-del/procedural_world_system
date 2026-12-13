#include "planet/renderer.hpp"
#include "planet/descent_key.hpp"
#include "planet/landscape.hpp"
#include "planet/karst.hpp"
#include "planet/win32_audio.hpp"
#include "planet/win32_dialogs.hpp"
#include "planet/state.hpp"
#include <shellapi.h>
#include <windowsx.h>
#include <chrono>
#include <fstream>
#include <memory>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
using namespace planet;
enum class CaveEntrance { Hillside, Doline, Shaft };
struct Options {
    Config config;
    Preferences preferences;
    std::filesystem::path settingsPath,saveDirectory;
    unsigned menuSeedChanges=0;
    bool resumeExplicit=false,noResume=false,noAutosave=false,worldOptions=false;
    std::string settingsWarning;
    int frames=0;
    bool proceduralMaterials=true,grassShaders=true,caustics=true,foliageShaders=true,foliage=true;
    bool ice=true;double iceHours=0;std::optional<IceExperiment> iceMode;
    bool globe=false, detail=true, wind=true, clouds=true, water=true, erosion=true, paused=false, windTracers=false;
    double weatherSeconds=0, rainMmH=0,walkSeconds=0;
    bool landforms=true,caves=true,headlamp=true;
    std::optional<Landform> landmark;
    std::optional<CaveEntrance> caveEntrance;
    std::optional<double> waterWind,diveDepth;
    bool coast=false,waterMotion=true;
    bool youngFlora=false,plantGrowth=true,grove=false,meadow=false;
    std::optional<double> floraDay;
    double growDays=0,growthRate=1;
    bool globalWeather=true;
    double globalHours=0;
    std::optional<StormKind> storm;
    WeatherLayer weatherLayer=WeatherLayer::Clouds;
    bool geologyView=false;
    bool sound=true;
    bool sky=true,shadows=true,lookAtSun=false,lookAtMoon=false;
    std::optional<SkyScene> skyScene;
    bool rivers=true,inlandWaters=true,fauna=true,deer=false;
    double faunaSeconds=0,snowSeconds=0;
    bool snow=true,phenomenaEnabled=true;
    std::optional<Phenomenon> phenomenon;
    std::optional<SnowExperiment> snowSite;
    std::optional<Biome> forestSite;
    std::optional<StoneVisit> stones;
    std::optional<RiverKind> riverSite;
    std::optional<double> solarHour;
    std::optional<std::array<double,2>> look;
    double volume=.55;
    std::filesystem::path audioCapture;
    SurfaceStyle surfaceStyle=SurfaceStyle::Natural;
    std::filesystem::path capture, report;
};
void readUserSettings(Options& options) {
    const auto saved=loadPreferences(options.settingsPath);options.preferences=saved.value;options.settingsWarning=saved.warning;
    options.config.seed=saved.value.seed;options.volume=saved.value.volume/100.0;
    options.surfaceStyle=saved.value.grid ? SurfaceStyle::Grid : SurfaceStyle::Natural;
    options.sky=saved.value.sky;options.shadows=saved.value.shadows;
    const auto& modules=saved.value.modules;
    options.detail=modules.requested(Module::SurfaceDetail);options.wind=modules.requested(Module::Wind);
    options.clouds=modules.requested(Module::Clouds);options.water=modules.requested(Module::Hydrology);
    options.erosion=modules.requested(Module::Erosion);options.landforms=modules.requested(Module::Landforms);
    options.caves=modules.requested(Module::Caves);options.waterMotion=modules.requested(Module::WaterMotion);
    options.plantGrowth=modules.requested(Module::PlantGrowth);options.globalWeather=modules.requested(Module::GlobalWeather);
    options.sound=modules.requested(Module::Sound);
    options.ice=modules.requested(Module::Ice);options.rivers=modules.requested(Module::Rivers);options.inlandWaters=modules.requested(Module::InlandWaters);options.fauna=modules.requested(Module::Fauna);options.snow=modules.requested(Module::Snow);options.phenomenaEnabled=modules.requested(Module::Phenomena);
}
Options parseOptions() {
    int argc=0;
    LPWSTR* argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(!argv) throw std::runtime_error("Cannot parse command line");
    Options options;
    try {
        options.settingsPath=defaultPreferencesPath();
        for(int i=1;i<argc;++i) if(std::wstring_view(argv[i])==L"--settings") {
            if(++i>=argc || std::wstring_view(argv[i]).empty()) throw std::invalid_argument("Missing settings path");
            options.settingsPath=argv[i];
        }
        readUserSettings(options);
        for(int i=1;i<argc;++i) {
            const std::wstring arg=argv[i];
            constexpr std::array neutral{L"--settings",L"--save-dir",L"--resume",L"--no-resume",L"--no-autosave",L"--frames",L"--capture",L"--report",L"--paused",L"--audio-capture",L"--volume",L"--surface-style",L"--basic-materials",L"--basic-grass",L"--basic-foliage",L"--no-foliage-motion",L"--no-caustics",L"--no-sky",L"--no-shadows",L"--no-sound",L"--geology"};
            if(std::none_of(neutral.begin(),neutral.end(),[&](auto value){return arg==value;})) options.worldOptions=true;
            const auto next=[&]() -> std::wstring {
                if(++i>=argc) throw std::invalid_argument("Missing command-line value");
                return argv[i];
            };
            if(arg==L"--settings") { (void)next(); }
            else if(arg==L"--save-dir") options.saveDirectory=next();
            else if(arg==L"--resume") options.resumeExplicit=true;
            else if(arg==L"--no-resume") options.noResume=true;
            else if(arg==L"--no-autosave") options.noAutosave=true;
            else if(arg==L"--seed") {
                const auto value=next();
                if(value.find_first_not_of(L"0123456789")!=value.npos) throw std::invalid_argument("Invalid seed");
                const auto seed=parseSeed(std::string(value.begin(),value.end()));
                if(!seed) throw std::invalid_argument("Invalid seed");
                options.config.seed=*seed;
            } else if(arg==L"--frames") {
                const auto value=next(); std::size_t used=0;
                options.frames=std::stoi(value,&used);
                if(used!=value.size() || options.frames<1 || options.frames>100000) throw std::invalid_argument("Invalid frame count");
            } else if(arg==L"--capture") options.capture=next();
            else if(arg==L"--report") options.report=next();
            else if(arg==L"--globe") options.globe=true;
            else if(arg==L"--no-sky") options.sky=false;
            else if(arg==L"--no-shadows") options.shadows=false;
            else if(arg==L"--no-rivers") options.rivers=false;
            else if(arg==L"--no-inland-waters") options.inlandWaters=false;
            else if(arg==L"--river") {const auto value=next();options.riverSite=riverKind(std::string(value.begin(),value.end()));if(!options.riverSite) throw std::invalid_argument("River must be stream, small, river, major, great or island");}
            else if(arg==L"--look-at-sun") options.lookAtSun=true;
            else if(arg==L"--look-at-moon") options.lookAtMoon=true;
            else if(arg==L"--sky-scene") {
                const auto value=next();options.skyScene=skyScene(std::string(value.begin(),value.end()));
                if(!options.skyScene) throw std::invalid_argument("Sky scene must be day, dusk, moonlit or moonless");
            }
            else if(arg==L"--solar-hour" || arg==L"--look") {
                const auto number=[&]() {const auto value=next();std::size_t used=0;const double n=std::stod(value,&used);
                    if(used!=value.size() || !std::isfinite(n)) throw std::invalid_argument("Invalid sky view option");
                    return n;};
                if(arg==L"--solar-hour") {const double hour=number();if(hour<0 || hour>24) throw std::invalid_argument("Solar hour must be 0..24");options.solarHour=hour;}
                else {const double heading=number(),pitch=number();if(heading<0 || heading>360 || std::abs(pitch)>88) throw std::invalid_argument("Look requires heading 0..360 and pitch -88..88 degrees");options.look=std::array{heading,pitch};}
            }
            else if(arg==L"--no-detail") options.detail=false;
            else if(arg==L"--no-weather") options.wind=false;
            else if(arg==L"--no-sound") options.sound=false;
            else if(arg==L"--audio-capture") options.audioCapture=next();
            else if(arg==L"--volume") {
                const auto value=next();std::size_t used=0;const double volume=std::stod(value,&used);
                if(used!=value.size() || !std::isfinite(volume) || volume<0 || volume>100) throw std::invalid_argument("Volume must be 0..100 percent");
                options.volume=volume/100;
            }
            else if(arg==L"--no-global-weather") options.globalWeather=false;
            else if(arg==L"--storm") {
                const auto value=next();options.storm=stormKind(std::string(value.begin(),value.end()));
                if(!options.storm) throw std::invalid_argument("Storm must be cyclone, hurricane or thunderstorm");
            }
            else if(arg==L"--global-hours") {
                const auto value=next();std::size_t used=0;options.globalHours=std::stod(value,&used);
                if(used!=value.size() || !std::isfinite(options.globalHours) || options.globalHours<0 || options.globalHours>240)
                    throw std::invalid_argument("Global preview must be 0..240 hours");
            }
            else if(arg==L"--geology") {options.weatherLayer=WeatherLayer::Geology;options.geologyView=true;}
            else if(arg==L"--weather-layer") {
                const auto value=next();
                if(value==L"clouds") options.weatherLayer=WeatherLayer::Clouds;
                else if(value==L"pressure") options.weatherLayer=WeatherLayer::Pressure;
                else if(value==L"wind") options.weatherLayer=WeatherLayer::Wind;
                else if(value==L"rivers") options.weatherLayer=WeatherLayer::Rivers;
                else if(value==L"currents") options.weatherLayer=WeatherLayer::Currents;
                else if(value==L"geology") options.weatherLayer=WeatherLayer::Geology;
                else if(value==L"off") options.weatherLayer=WeatherLayer::Off;
                else throw std::invalid_argument("Layer must be clouds, pressure, wind, rivers, currents, geology or off");
            }
            else if(arg==L"--no-clouds") options.clouds=false;
            else if(arg==L"--no-water") options.water=false;
            else if(arg==L"--no-erosion") options.erosion=false;
            else if(arg==L"--no-landforms") options.landforms=false;
            else if(arg==L"--no-caves") options.caves=false;
            else if(arg==L"--no-headlamp") options.headlamp=false;
            else if(arg==L"--coast") options.coast=true;
            else if(arg==L"--no-water-motion") options.waterMotion=false;
            else if(arg==L"--young-flora") options.youngFlora=true;
            else if(arg==L"--grove") options.grove=true;
            else if(arg==L"--rocks") {
                const auto name=next();options.stones=stoneVisit(std::string(name.begin(),name.end()));
                if(!options.stones) throw std::invalid_argument("Fieldstone site must be pile, moss or dry");
            }
            else if(arg==L"--forest") {
                const auto value=next();options.forestSite=forestType(std::string(value.begin(),value.end()));
                if(!options.forestSite) throw std::invalid_argument("Forest must be jungle, temperate, taiga or mixed");
            }
            else if(arg==L"--meadow") options.meadow=true;
            else if(arg==L"--flora-day") {
                const auto value=next();std::size_t used=0;const double day=std::stod(value,&used);
                if(used!=value.size() || !std::isfinite(day) || std::abs(day)>1e7) throw std::invalid_argument("Invalid biological calendar day");
                options.floraDay=day;
            }
            else if(arg==L"--no-growth") options.plantGrowth=false;
            else if(arg==L"--grow-days" || arg==L"--growth-rate") {
                const auto value=next();std::size_t used=0;const double number=std::stod(value,&used);
                const bool rate=arg==L"--growth-rate";
                if(used!=value.size() || !std::isfinite(number) || number<(rate ? 1 : 0) || number>(rate ? 2592000 : 365250))
                    throw std::invalid_argument("Growth days must be 0..365250; rate 1..2592000");
                if(rate) options.growthRate=number; else options.growDays=number;
            }
            else if(arg==L"--wind-m-s" || arg==L"--dive-depth") {
                const auto value=next(); std::size_t used=0; const double number=std::stod(value,&used);
                if(used!=value.size() || !std::isfinite(number) || number<0 || number>(arg==L"--wind-m-s" ? 40 : 200))
                    throw std::invalid_argument("Water wind must be 0..40 m/s; dive depth 0..200 m");
                if(arg==L"--wind-m-s") options.waterWind=number; else options.diveDepth=number;
            }
            else if(arg==L"--snow") {
                const auto value=next();options.snowSite=snowExperiment(std::string(value.begin(),value.end()));
                if(!options.snowSite) throw std::invalid_argument("Snow must be natural, fine, large, blizzard, drifting or thaw");
            }
            else if(arg==L"--phenomenon") {
                const auto value=next();options.phenomenon=phenomenonType(std::string(value.begin(),value.end()));
                if(!options.phenomenon) throw std::invalid_argument("Phenomenon must be natural, rainbow, halo, pillar, aurora, lightning, fog or dust");
            }
            else if(arg==L"--no-phenomena") options.phenomenaEnabled=false;
            else if(arg==L"--no-ice") options.ice=false;
            else if(arg==L"--no-caustics") options.caustics=false;
            else if(arg==L"--ice") {const auto value=next();options.iceMode=iceExperiment(std::string(value.begin(),value.end()));if(!options.iceMode) throw std::invalid_argument("Ice must be natural, freeze or thaw");}
            else if(arg==L"--ice-hours") {const auto value=next();std::size_t used=0;options.iceHours=std::stod(value,&used);if(used!=value.size() || !std::isfinite(options.iceHours) || options.iceHours<0 || options.iceHours>168) throw std::invalid_argument("Ice preview must be 0..168 hours");}
            else if(arg==L"--no-snow") options.snow=false;
            else if(arg==L"--snow-seconds") {
                const auto value=next();std::size_t used=0;options.snowSeconds=std::stod(value,&used);
                if(used!=value.size() || !std::isfinite(options.snowSeconds) || options.snowSeconds<0 || options.snowSeconds>3600)
                    throw std::invalid_argument("Snow preview must be 0..3600 seconds");
            }
            else if(arg==L"--deer") options.deer=true;
            else if(arg==L"--no-fauna") options.fauna=false;
            else if(arg==L"--fauna-seconds") {
                const auto value=next();std::size_t used=0;options.faunaSeconds=std::stod(value,&used);
                if(used!=value.size() || !std::isfinite(options.faunaSeconds) || options.faunaSeconds<0 || options.faunaSeconds>3600)
                    throw std::invalid_argument("Fauna preview must be 0..3600 seconds");
            }
            else if(arg==L"--cave-entrance") {
                const auto value=next();
                if(value==L"hillside") options.caveEntrance=CaveEntrance::Hillside;
                else if(value==L"doline") options.caveEntrance=CaveEntrance::Doline;
                else if(value==L"shaft") options.caveEntrance=CaveEntrance::Shaft;
                else throw std::invalid_argument("Cave entrance must be hillside, doline or shaft");
            }
            else if(arg==L"--landmark") {
                const auto value=next(); options.landmark=landmarkType(std::string(value.begin(),value.end()));
                if(!options.landmark) throw std::invalid_argument("Landmark must be cave, canyon, mountains, valley, gorge, wetland, pond, lake, bay, cliff, spit or grotto");
            }
            else if(arg==L"--walk-seconds") {
                const auto value=next(); std::size_t used=0; options.walkSeconds=std::stod(value,&used);
                if(used!=value.size() || !std::isfinite(options.walkSeconds) || options.walkSeconds<0 || options.walkSeconds>120)
                    throw std::invalid_argument("Walking preview must be in [0,120] seconds");
            }
            else if(arg==L"--paused") options.paused=true;
            else if(arg==L"--wind-tracers") options.windTracers=true;
            else if(arg==L"--rain-mm-h") {
                const auto value=next(); std::size_t used=0; options.rainMmH=std::stod(value,&used);
                if(used!=value.size() || !std::isfinite(options.rainMmH) || options.rainMmH<0 || options.rainMmH>200)
                    throw std::invalid_argument("Rain experiment must be in [0,200] mm/h");
            }
            else if(arg==L"--weather-seconds" || arg==L"--simulate-seconds") {
                const auto value=next(); std::size_t used=0;
                options.weatherSeconds=std::stod(value,&used);
                if(used!=value.size() || !std::isfinite(options.weatherSeconds) || options.weatherSeconds<0 || options.weatherSeconds>3600)
                    throw std::invalid_argument("Weather advance must be in [0,3600] seconds");
            }
            else if(arg==L"--basic-materials") options.proceduralMaterials=false;
            else if(arg==L"--basic-grass") options.grassShaders=false;
            else if(arg==L"--basic-foliage") options.foliageShaders=false;
            else if(arg==L"--no-foliage-motion") options.foliage=false;
            else if(arg==L"--surface-style") {
                const auto value=next();
                if(value==L"natural") options.surfaceStyle=SurfaceStyle::Natural;
                else if(value==L"grid") options.surfaceStyle=SurfaceStyle::Grid;
                else if(value==L"wireframe") options.surfaceStyle=SurfaceStyle::Wireframe;
                else throw std::invalid_argument("Surface style must be natural, grid or wireframe");
            }
            else throw std::invalid_argument("Unknown command-line option");
        }
    } catch(...) { LocalFree(argv); throw; }
    LocalFree(argv);
    if(options.iceHours>0 && !options.iceMode) throw std::invalid_argument("--ice-hours requires --ice");
    if(options.iceMode && !options.ice) throw std::invalid_argument("--ice requires Ice enabled");
    if(options.snowSeconds>0 && !options.snowSite) throw std::invalid_argument("--snow-seconds requires --snow");
    if(!options.capture.empty() && options.frames==0) options.frames=3;
    if(options.saveDirectory.empty()) options.saveDirectory=options.settingsPath.parent_path()/L"saves";
    if(options.caveEntrance) {
        if(options.landmark && *options.landmark!=Landform::Karst) throw std::invalid_argument("Choose a cave for the requested entrance");
        options.landmark=Landform::Karst;
    }
    if(options.resumeExplicit && (options.noResume || options.worldOptions)) throw std::invalid_argument("--resume cannot be combined with --no-resume or world-generation options");
    return options;
}
World configuredWorld(const Options& options) {
    World world(options.config);auto& modules=world.modules();
    modules=options.preferences.modules;
    modules.set(Module::SurfaceDetail,options.detail);modules.set(Module::Wind,options.wind);modules.set(Module::Clouds,options.clouds);
    modules.set(Module::Hydrology,options.water);modules.set(Module::Erosion,options.erosion);
    modules.set(Module::Landforms,options.landforms);modules.set(Module::Caves,options.caves);
    modules.set(Module::WaterMotion,options.waterMotion);modules.set(Module::PlantGrowth,options.plantGrowth);
    modules.set(Module::GlobalWeather,options.globalWeather);modules.set(Module::Sound,options.sound);modules.set(Module::Rivers,options.rivers);modules.set(Module::InlandWaters,options.inlandWaters);modules.set(Module::Fauna,options.fauna);modules.set(Module::Snow,options.snow);modules.set(Module::Phenomena,options.phenomenaEnabled);modules.set(Module::Ice,options.ice);return world;
}
template<class T,class Action>
void addChoices(std::vector<ExperimentButton>& buttons,const wchar_t* group,
                std::initializer_list<std::pair<const wchar_t*,T>> choices,Action perform) {
    for(const auto& [label,value]:choices)
        buttons.push_back({group,label,[perform,value]{perform(value);}});
}
class Application {
public:
    Application(Options options,std::unique_ptr<LoadedState> loaded,unsigned slot) :
        options_(std::move(options)),world_(loaded ? std::move(loaded->world) : configuredWorld(options_)),
        explorer_(loaded ? std::move(loaded->explorer) : Explorer(world_)),
        simulation_(loaded ? std::move(loaded->simulation) : Simulation(world_,explorer_.up(),view_.seconds,options_.waterWind,options_.globalHours)) {
        view_.seconds+=simulation_.global.elapsed();view_.weatherLayer=options_.weatherLayer;view_.surfaceStyle=options_.surfaceStyle;
        view_.volume=options_.volume;view_.gamma=options_.preferences.gamma;view_.brightness=options_.preferences.brightness;
        view_.interfaceVisible=options_.preferences.interfaceVisible;
        view_.crosshair=options_.preferences.crosshair;view_.surfaceInfo=options_.preferences.surfaceInfo;
        view_.foliageEnabled=options_.foliage;view_.causticsEnabled=options_.caustics;view_.skyEnabled=options_.sky;view_.shadowsEnabled=options_.shadows;
        view_.paused=options_.paused; view_.windTracers=options_.windTracers; view_.headlamp=options_.headlamp;
        if(loaded) {restoreSession(*loaded,slot);return;}
        simulation_.flora.setYoung(options_.youngFlora);simulation_.flora.setRate(options_.growthRate);
        if(options_.floraDay) simulation_.flora.setCalendarDay(*options_.floraDay);
        simulation_.flora.advanceDays(world_,options_.growDays);
        simulation_.setRainExperiment(options_.rainMmH);
        simulation_.advance(world_,explorer_.up(),0);
        explorer_.teleport(world_,explorer_.up(),&simulation_.water);
        orientLanding(); noon();
        if(options_.landmark) visitLandmark(*options_.landmark,options_.diveDepth.has_value(),options_.caveEntrance);
        if(options_.grove) visitGrove();
        if(options_.forestSite) visitForest(*options_.forestSite);
        if(options_.stones) visitStones(*options_.stones);
        if(options_.meadow) visitMeadow();
        if(options_.deer) visitDeer();
        if(options_.snowSite) visitSnow(*options_.snowSite);
        if(options_.phenomenon) visitPhenomenon(*options_.phenomenon);
        if(options_.coast || (options_.diveDepth && !options_.landmark && !options_.riverSite)) visitCoast(options_.diveDepth.has_value());
        if(options_.riverSite) visitRiver(*options_.riverSite,options_.diveDepth.has_value());
        if(options_.iceMode && !options_.landmark && !options_.riverSite && !options_.coast && !options_.diveDepth) visitLandmark(Landform::Pond);
        if(options_.iceMode) simulation_.water.setIceExperiment(*options_.iceMode);
        if(options_.storm && !visitStorm(*options_.storm)) throw std::runtime_error("No active storm of the requested kind on this planet");
        simulation_.advance(world_,explorer_.up(),0);
        for(double remaining=options_.weatherSeconds+options_.snowSeconds;remaining>1e-9;) {
            const double step=std::min(60.0,remaining);
            simulation_.advance(world_,explorer_.up(),step); view_.seconds+=step; remaining-=step;
        }
        if(options_.iceHours>0) simulation_.water.previewIce(world_,simulation_.weather,options_.iceHours*3600);
        if(options_.diveDepth) {
            const double heading=explorer_.heading();
            explorer_.dive(world_,explorer_.up(),*options_.diveDepth,&simulation_.water,&simulation_.motion);
            explorer_.look(heading,radians(-18));
        }
        for(double left=options_.walkSeconds;left>1e-9;) {
            const double dt=std::min(left,0.1); explorer_.update(world_,{1,0,0,false,false},dt,&simulation_.water,&simulation_.motion,&simulation_.flora);
            simulation_.advance(world_,explorer_.up(),0); left-=dt;
        }
        view_.globe=options_.globe;
        if(options_.skyScene) setSkyScene(*options_.skyScene);
        if(options_.solarHour) {
            view_.seconds=solarHourTime(world_.config(),explorer_.up(),view_.seconds,*options_.solarHour);
            simulation_.setClock(view_.seconds);
        }
        if(options_.lookAtSun || options_.lookAtMoon) {
            const auto sun=options_.lookAtMoon ? moonPosition(world_.config(),explorer_.up(),explorer_.altitude(),view_.seconds).direction :
                orbit(world_.config(),view_.seconds).sunDirection;
            const double heading=std::atan2(dot(sun,east(explorer_.up())),dot(sun,north(explorer_.up())));
            explorer_.look(std::remainder(heading-explorer_.heading(),tau),std::asin(clamp(dot(sun,explorer_.up()),-1.0,1.0))-explorer_.pitch());
        }
        if(options_.look) explorer_.look(radians((*options_.look)[0])-explorer_.heading(),radians((*options_.look)[1])-explorer_.pitch());
        view_.globeCamera.center(explorer_.up());
        simulation_.fauna.advance(world_,explorer_.up(),options_.faunaSeconds,explorer_.altitude(),!view_.globe && !explorer_.underground(),false);
        if(options_.resumeExplicit) {
            try {if(slotExists(autoSlot)) {loadGame(autoSlot);autoLoaded_=true;if(options_.paused)view_.paused=true;}}
            catch(const std::exception& error) {stateWarning_=error.what();autoSaveBlocked_=true;}
        }
        if(options_.geologyView) view_.weatherLayer=options_.weatherLayer;
    }
    ~Application() {
        audio_.reset();
        captureMouse(false); renderer_.reset();
        if(context_) { wglMakeCurrent(nullptr,nullptr); wglDeleteContext(context_); }
        if(dc_ && window_) ReleaseDC(window_,dc_);
        if(window_) DestroyWindow(window_);
    }
    bool returningToMenu() const {return returnToMenu_;}
    int run(HINSTANCE instance,int show,bool fromMenu) {
        WNDCLASSW wc{};
        wc.style=CS_OWNDC|CS_HREDRAW|CS_VREDRAW;
        wc.lpfnWndProc=procedure; wc.hInstance=instance;
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW); wc.lpszClassName=L"PlanetLabWindow";
        if(!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) throw std::runtime_error("Cannot register window class");
        MONITORINFO monitor{};monitor.cbSize=sizeof(MONITORINFO);
        if(!GetMonitorInfoW(MonitorFromPoint(POINT{0,0},MONITOR_DEFAULTTOPRIMARY),&monitor)) throw std::runtime_error("Cannot read monitor work area");
        const auto& work=monitor.rcWork;
        initialLayout_=defaultWindowLayout(work.left,work.top,work.right-work.left,work.bottom-work.top);
        window_=CreateWindowExW(0,wc.lpszClassName,L"PlanetLab - Procedural Planet Simulator",
            WS_OVERLAPPEDWINDOW,initialLayout_.x,initialLayout_.y,initialLayout_.width,initialLayout_.height,
            nullptr,nullptr,instance,this);
        if(!window_) throw std::runtime_error("Cannot create window");
        dc_=GetDC(window_);
        PIXELFORMATDESCRIPTOR format{};
        format.nSize=sizeof(format); format.nVersion=1;
        format.dwFlags=PFD_DRAW_TO_WINDOW|PFD_SUPPORT_OPENGL|PFD_DOUBLEBUFFER;
        format.iPixelType=PFD_TYPE_RGBA; format.cColorBits=24; format.cDepthBits=24;format.cStencilBits=8;
        const int chosen=ChoosePixelFormat(dc_,&format);
        if(!chosen || !SetPixelFormat(dc_,chosen,&format)) throw std::runtime_error("Cannot select OpenGL pixel format");
        context_=wglCreateContext(dc_);
        if(!context_ || !wglMakeCurrent(dc_,context_)) throw std::runtime_error("Cannot create OpenGL context");
        renderer_=std::make_unique<Renderer>(dc_,options_.proceduralMaterials,options_.grassShaders,options_.foliageShaders);
        audio_=std::make_unique<WavePlayer>(!options_.audioCapture.empty());
        audio_->update(soundSampler_.sample(world_,simulation_,explorer_,view_.volume,view_.paused,view_.globe));
        RAWINPUTDEVICE mouse{0x01,0x02,0,window_};
        if(!RegisterRawInputDevices(&mouse,1,sizeof(mouse))) throw std::runtime_error("Cannot register raw mouse input");
        ShowWindow(window_,show==SW_SHOWMAXIMIZED ? SW_SHOWNORMAL : show); UpdateWindow(window_);
        if(!stateWarning_.empty() && !options_.frames) MessageBoxW(window_,L"Не удалось загрузить автосохранение и его резервную копию. Открыт исходный мир; повреждённый слот не будет перезаписан в этом сеансе. Можно загрузить другой слот или выбрать новый Seed.",L"PlanetLab — Автосохранение",MB_OK|MB_ICONWARNING);
        if(!options_.settingsWarning.empty() && options_.frames==0)
            MessageBoxW(window_,L"Не удалось прочитать настройки. Использованы стандартные значения. Исходный файл будет заменён только при нажатии ОК в настройках.",L"PlanetLab — Настройки",MB_OK|MB_ICONWARNING);
        if(fromMenu && !view_.globe) captureMouse(true);
        using Clock=std::chrono::steady_clock;
        auto last=Clock::now();
        int frames=0;
        double renderTime=0, longestRender=0;
        constexpr std::array<const char*,20> phaseNames{"navigation","simulation","audio","render","swap","terrain_build","plants_build","shadow_build","shadows","water","rivers","weather","sky","fauna","snow","phenomena","grass","optics","foliage","frame_work"};
        std::array<double,20> phaseTotals{},steadyTotals{},phasePeaks{};
        std::vector<double> steadyFrames,steadyIntervals;
        Clock::time_point previousPresent{};
        double intervalTotal=0;
        unsigned steadyCount=0;
        const auto milliseconds=[](Clock::time_point a,Clock::time_point b) {return std::chrono::duration<double,std::milli>(b-a).count();};
        while(running_) {
            MSG message{};
            while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) {
                if(message.message==WM_QUIT) running_=false;
                TranslateMessage(&message); DispatchMessageW(&message);
            }
            if(!running_) break;
            if(IsIconic(window_)) {SoundScene quiet;audio_->update(quiet);Sleep(50);last=Clock::now();continue;}
            const auto now=Clock::now();
            if(now>noticeUntil_) view_.notice.clear();
            if(resetFrameClock_) {last=now;resetFrameClock_=false;}
            const double elapsed=std::chrono::duration<double>(now-last).count();
            last=now;
            const double dt=clamp(elapsed,0.0,0.1);
            view_.frameSeconds=dt;view_.realSeconds=std::max(0.,elapsed);
            view_.fps=mix(view_.fps,1/std::max(elapsed,0.001),0.04);
            view_.timeScale=std::min(view_.timeScale,maximumTimeScale(world_.modules()));
            const double modelDt=view_.paused ? 0 : dt*view_.timeScale;
            view_.seconds+=modelDt;
            Input input;
            if(view_.captured && !view_.globe) {
                const auto down=[](int key) { return (GetAsyncKeyState(key)&0x8000)!=0; };
                input.forward=static_cast<double>(down('W'))-static_cast<double>(down('S'));
                input.right=static_cast<double>(down('D'))-static_cast<double>(down('A'));
                input.vertical=static_cast<double>(down(VK_SPACE))-descentKey_.fraction(GetTickCount(),dt);
                input.sprint=down(VK_LSHIFT); input.jump=down(VK_SPACE);
            }
            const auto navigationStart=Clock::now();
            explorer_.update(world_,input,view_.globe ? 0 : dt,&simulation_.water,&simulation_.motion,&simulation_.flora,modelDt>0);
            if(!explorer_.handsFree()) view_.hands=HandMode::Lowered;
            if(!swordReady()) swordActions_.cancel();
            view_.swordMotion=swordActions_.update(GetTickCount(),dt);
            const auto simulationStart=Clock::now();
            simulation_.water.snow.setObserved(!view_.globe && !explorer_.underground() &&
                explorer_.altitude()-world_.surface(explorer_.up())<350 && (!explorer_.flying || explorer_.flightSpeed<2000));
            simulation_.advance(world_,explorer_.up(),modelDt);
            const auto eyeWater=liquidAt(world_,&simulation_.water,&simulation_.motion,explorer_.up());
            explorer_.updateImmersion(eyeWater);
            const double faunaDt=world_.modules().enabled(Module::Fauna) ? modelDt : 0;
            simulation_.fauna.advance(world_,explorer_.up(),faunaDt,explorer_.altitude(),!view_.globe && !explorer_.underground());
            const auto audioStart=Clock::now();
            auto acoustics=soundSampler_.sample(world_,simulation_,explorer_,view_.volume,view_.paused,view_.globe);
            if(!focused_) acoustics.audible=false;
            audio_->update(acoustics);view_.audioAvailable=audio_->available();
            const auto renderStart=Clock::now();
            renderer_->draw(world_,explorer_,simulation_,view_,eyeWater);
            const double renderMs=std::chrono::duration<double,std::milli>(Clock::now()-renderStart).count();
            renderTime+=renderMs; longestRender=std::max(longestRender,renderMs);
            ++frames;
            if(options_.frames>0 && frames>=options_.frames) {
                if(!options_.capture.empty()) renderer_->capture(options_.capture,view_.width,view_.height);
                running_=false;
            }
            const auto error=glGetError();
            if(error!=GL_NO_ERROR) throw std::runtime_error("OpenGL error " + std::to_string(error));
            const auto swapStart=Clock::now();
            if(!SwapBuffers(dc_)) throw std::runtime_error("SwapBuffers failed");
            if(!options_.report.empty()) {
                const auto present=Clock::now();
                const auto& r=renderer_->timings();
                std::array<double,20> sample{milliseconds(navigationStart,simulationStart),milliseconds(simulationStart,audioStart),milliseconds(audioStart,renderStart),renderMs,milliseconds(swapStart,present),r.terrain,r.plants,r.shadowBuild,r.shadows,r.water,r.rivers,r.weather,r.sky,r.fauna,r.snow,r.phenomena,r.grass,r.optics,r.foliage,0};
                for(unsigned i=0;i<5;++i) sample.back()+=sample[i];
                for(std::size_t i=0;i<sample.size();++i) {
                    phaseTotals[i]+=sample[i];if(frames>5) {steadyTotals[i]+=sample[i];phasePeaks[i]=std::max(phasePeaks[i],sample[i]);}
                }
                if(frames>5) {
                    ++steadyCount;
                    const double interval=milliseconds(previousPresent,present);intervalTotal+=interval;
                    if(steadyFrames.size()<10000) {steadyFrames.push_back(sample.back());steadyIntervals.push_back(interval);}
                }
                previousPresent=present;
            }
            // Limit cheap frames to the existing 8 ms cadence. Rendering and
            // buffer presentation already spend the budget on a busy shore.
            const auto remaining=std::chrono::milliseconds(8)-(Clock::now()-now);
            if(remaining>=std::chrono::milliseconds(1))
                Sleep(static_cast<DWORD>(std::chrono::duration_cast<std::chrono::milliseconds>(remaining).count()));
        }
        autosave();
        audio_->stop();if(!options_.audioCapture.empty()) audio_->saveCapture(options_.audioCapture);
        if(!options_.report.empty()) {
            std::ofstream out(options_.report);
            if(!out) throw std::runtime_error("Cannot open smoke report");
            const auto& hit=renderer_->surfaceHit();
            out << "crosshair_visible=" << (view_.crosshair && !view_.globe)
                << "\nsurface_info_visible=" << (view_.surfaceInfo && hit.has_value())
                << "\nsurface_kind=" << (hit ? surfaceName(hit->kind) : "NONE")
                << "\nsurface_distance_m=" << (hit ? hit->distance : -1.) << '\n';
            if(hit) {
                out << "surface_id=" << hit->id << std::setprecision(16)
                    << "\nsurface_point=" << hit->point.x << ' ' << hit->point.y << ' ' << hit->point.z
                    << "\nsurface_normal=" << hit->normal.x << ' ' << hit->normal.y << ' ' << hit->normal.z << std::setprecision(6) << '\n';
            }
            if(view_.weatherLayer==WeatherLayer::Geology) {
                const auto field=observeGeology(world_,explorer_,simulation_.water,view_);
                const auto& column=field.column;const auto& t=column.tectonics;
                out << "geology_plate=" << t.plate << "\ngeology_boundary=" << boundaryName(t.boundary)
                    << "\ncrust_thickness_km=" << t.thickness/1000 << "\nsurface_rock=" << rockName(column.rockAt(column.surface).rock)
                    << "\nobserved_rock=" << rockName(column.rockAt(field.observationElevation).rock) << '\n';
            }
            out << "terrain_async_started=" << renderer_->terrainJobs() << "\nterrain_async_uploaded=" << renderer_->terrainUploads()
                << "\nterrain_async_discarded=" << renderer_->terrainDiscarded() << "\nterrain_spacing_m=" << renderer_->surfaceSpacing() << '\n';
            out << "shadow_async_started=" << renderer_->shadowJobs() << "\nshadow_async_uploaded=" << renderer_->shadowUploads() << '\n';
            for(std::size_t i=0;i<phaseNames.size();++i) out << "profile_" << phaseNames[i] << "_mean_ms=" << phaseTotals[i]/std::max(1,frames)
                << "\nprofile_" << phaseNames[i] << "_steady_ms=" << steadyTotals[i]/std::max(1U,steadyCount)
                << "\nprofile_" << phaseNames[i] << "_max_ms=" << phasePeaks[i] << '\n';
            if(!steadyFrames.empty()) {
                std::sort(steadyFrames.begin(),steadyFrames.end());
                std::sort(steadyIntervals.begin(),steadyIntervals.end());
                out << "profile_present_interval_ms=" << intervalTotal/steadyCount
                    << "\nprofile_present_p95_ms=" << steadyIntervals[(steadyIntervals.size()-1)*95/100] << '\n';
                out << "profile_samples=" << steadyFrames.size() << "\nprofile_frame_p50_ms=" << steadyFrames[steadyFrames.size()/2]
                    << "\nprofile_frame_p95_ms=" << steadyFrames[(steadyFrames.size()-1)*95/100] << "\nprofile_frame_max_ms=" << steadyFrames.back() << '\n';
            }
            out << "status=ok\nframes=" << frames << "\nrenderer=" << renderer_->device()
                << "\nseed=" << world_.config().seed << "\nlatitude=" << degrees(latitude(explorer_.up()))
                << "\nlongitude=" << degrees(longitude(explorer_.up())) << "\naltitude_m=" << explorer_.altitude()
                << "\nheading_deg=" << degrees(explorer_.heading()) << "\npitch_deg=" << degrees(explorer_.pitch())
                << "\nflight=" << explorer_.flying << "\nglobe=" << view_.globe
                << "\ncursor_captured=" << view_.captured << "\ninterface_visible=" << view_.interfaceVisible
                << "\nglobe_latitude=" << degrees(latitude(view_.globeCamera.outward)) << "\nglobe_longitude=" << degrees(longitude(view_.globeCamera.outward))
                << "\nsettings_opened=" << settingsOpened_ << "\nsettings_saved=" << settingsSaved_
                << "\nteleport_requests=" << teleportRequests_ << "\nteleports_confirmed=" << teleportsConfirmed_ << "\nseed_changes=" << options_.menuSeedChanges
                << "\nunderground=" << explorer_.underground() << "\nheadlamp=" << view_.headlamp
                << "\nshaft_line=" << explorer_.onCaveRope() << "\ncave_triangles=" << renderer_->caveCount() << "\nlandform=" << landformName(world_.relief(explorer_.up()).type)
                << "\nmaterial_backend=" << renderer_->materialBackend()
                << "\nsurface_style=" << surfaceStyleName(view_.surfaceStyle)
                << "\nbody_triangles=" << renderer_->explorerPainter().triangles() << "\nbody_shadow_triangles=" << renderer_->explorerPainter().shadowTriangles()
                << "\nbody_crawl=" << renderer_->explorerPainter().pose().crawl
                << "\nhand_lift=" << renderer_->explorerPainter().pose().handLift
                << "\nsword_phase=" << renderer_->explorerPainter().pose().gear.phase
                << "\nsword_slash=" << view_.swordMotion.slash << "\nsword_thrust=" << view_.swordMotion.thrust
                << "\nsword_block=" << view_.swordMotion.block
                << "\nopponent_present=" << explorer_.opponent().has_value()
                << "\nopponent_distance_m=" << (explorer_.opponent() ?
                    length(explorer_.up()-explorer_.opponent()->up)*(world_.config().radius+explorer_.opponent()->elevation) : -1.)
                << "\nopponent_triangles=" << renderer_->opponentPainter().triangles()
                << "\nopponent_shadow_triangles=" << renderer_->opponentPainter().shadowTriangles()
                << "\nbody_left_planted=" << renderer_->explorerPainter().pose().boots[0].planted << "\nbody_right_planted=" << renderer_->explorerPainter().pose().boots[1].planted
                << "\ndetail_objects=" << renderer_->detailCount()
                << "\ndistant_trees=" << renderer_->distantTreeCount() << "\nhorizon_triangles=" << renderer_->horizonTriangles() << "\ndistant_clouds=" << renderer_->distantCloudCount()
                << "\ncloud_sprites=" << renderer_->cloudCount() << "\nweather_steps=" << simulation_.weather.steps()
                << "\nwind_tracers=" << view_.windTracers << "\npaused=" << view_.paused
                << "\nrender_mean_ms=" << renderTime/std::max(1,frames) << "\nrender_max_ms=" << longestRender << '\n';
            out << "flora_days=" << simulation_.flora.days() << "\nflora_rate=" << simulation_.flora.rate()
                << "\nyoung_flora=" << simulation_.flora.young() << "\nflora_panel=" << view_.floraInfo
                << "\nflora_plants=" << renderer_->plantCount() << "\nmarine_plants=" << renderer_->marineCount() << "\nfreshwater_plants=" << renderer_->freshwaterCount()
                << "\nflora_species=" << renderer_->plantSpeciesCount() << "\nflora_height_sum_m=" << renderer_->plantHeightSum()
                << "\nflora_maximum_height_m=" << renderer_->maximumPlantHeight() << "\nflora_trees=" << renderer_->treeCount() << "\nflora_liana_hosts=" << renderer_->lianaHosts()
                << "\nflora_calendar_day=" << simulation_.flora.calendarDay() << "\nflowering_plants=" << renderer_->floweringCount()
                << "\nbudding_plants=" << renderer_->buddingCount() << "\nseed_head_plants=" << renderer_->seedHeadCount() << '\n';
            out << "grass_backend=" << renderer_->grassRenderer().backend()
                << "\ngrass_short_clumps=" << renderer_->grassRenderer().shortCount() << "\ngrass_tall_clumps=" << renderer_->grassRenderer().tallCount()
                << "\ngrass_vertices=" << renderer_->grassRenderer().vertices() << "\ngrass_contact_cells=" << renderer_->grassField().activeCells()
                << "\ngrass_contact_bend=" << renderer_->grassField().maximumBend() << "\ngrass_wind_bend=" << renderer_->grassWindBend() << '\n';
            out << "foliage_backend=" << renderer_->foliageRenderer().backend()
                << "\nfoliage_plants=" << renderer_->foliageField().roots().size() << "\nfoliage_leaf_vertices=" << renderer_->foliageRenderer().leafVertices()
                << "\nfoliage_animated_vertices=" << renderer_->foliageRenderer().animatedVertices() << "\nfoliage_contacts=" << renderer_->foliageField().contacts()
                << "\nfoliage_contact_bend=" << renderer_->foliageField().maximumContact() << "\nfoliage_maximum_bend=" << renderer_->foliageField().maximumBend() << "\nfoliage_motion=" << view_.foliageEnabled << '\n';
            const auto iceHere=liquidAt(world_,&simulation_.water,&simulation_.motion,explorer_.up()).ice;
            const auto iceBudget=simulation_.water.iceBudget();
            out << "ice_backend=" << renderer_->iceBackend() << "\nice_experiment=" << iceExperimentName(simulation_.water.iceExperiment())
                << "\nice_thickness_m=" << iceHere.thickness << "\nice_cover=" << iceHere.cover << "\nice_supports=" << iceHere.supports
                << "\nice_stored_m3=" << iceBudget.storedM3 << "\nice_frozen_m3=" << iceBudget.frozenM3 << "\nice_melted_m3=" << iceBudget.meltedM3
                << "\nice_residual_m3=" << iceBudget.residual() << "\ncaustics_active=" << renderer_->causticsActive() << "\ncaustic_updates=" << renderer_->causticUpdates() << '\n';
            out << "stone_shader=" << renderer_->foliageRenderer().stoneShader() << '\n';
            const auto habitat=world_.climatology(explorer_.up());
            out << "inland_water=" << habitat.inland << "\nreference_water_level_m=" << habitat.waterLevel << "\nreference_water_depth_m=" << habitat.waterDepth << "\nwetness=" << habitat.wetness << "\nsand=" << habitat.sand << '\n';
            const auto& light=renderer_->illumination();
            const auto river=world_.modules().enabled(Module::Rivers) ? world_.waterNetwork()->sample(explorer_.up()) : RiverSample{};
            out << "river_wet=" << river.wet << "\nriver_width_m=" << river.width << "\nriver_depth_m=" << river.depth
                << "\nriver_level_m=" << river.level << "\nriver_discharge_m3_s=" << river.discharge << "\nriver_speed_m_s=" << river.speed
                << "\nriver_island=" << river.island << "\nriver_bank_grade=" << river.bankGrade
                << "\nglobe_major_river_lines=" << (view_.globe && world_.modules().enabled(Module::Rivers) && view_.weatherLayer!=WeatherLayer::Geology ? renderer_->mappedMajorRivers() : 0)
                << "\nriver_triangles=" << renderer_->riverTriangles() << "\nriver_shaded_vertices=" << renderer_->riverShadedVertices()
                << "\nwater_shaded_vertices=" << renderer_->waterShadedVertices() << "\nwater_surface_rebuilds=" << renderer_->waterSurfaceRebuilds() << '\n';
            out << "sky_enabled=" << view_.skyEnabled << "\nshadows_enabled=" << view_.shadowsEnabled
                << "\nshadow_support=" << renderer_->shadowSupport() << "\nshadows_used=" << renderer_->shadowsUsed()
                << "\nshadow_volume_triangles=" << renderer_->shadowCount() << "\nstars=" << renderer_->starCount()
                << "\nsun_elevation_deg=" << degrees(light.elevation) << "\nsun_angular_diameter_deg=" << degrees(light.angularRadius)*2
                << "\nsun_direct=" << light.direct << "\nsky_cloud_cover=" << light.cloudCover
                << "\nmoon_elevation_deg=" << degrees(light.moon.elevation) << "\nmoon_illuminated=" << light.moon.illuminated
                << "\nmoon_lux=" << light.moonLux << "\nsun_lux=" << light.sunLux << "\nsky_lux=" << light.skyLux
                << "\nlocal_light_lux=" << renderer_->meteredLux() << "\neye_gain=" << renderer_->eyeGain()
                << "\nshadow_source=" << (renderer_->shadowsUsed() ? (mainLight(light).lunar ? "moon" : "sun") : "none")
                << "\nstar_visibility=" << light.starVisibility << "\nstarlight_lux=" << light.starlightLux
                << "\nmodel_seconds=" << std::setprecision(15) << view_.seconds << std::setprecision(6) << '\n';
            out << "audio_device_opened=" << audio_->available() << "\naudio_error=" << audio_->error()
                << "\naudio_frames=" << audio_->frames() << "\naudio_submitted_buffers=" << audio_->submitted()
                << "\naudio_completed_buffers=" << audio_->completed() << "\naudio_peak_pcm=" << audio_->peak()
                << "\naudio_thunder_events=" << audio_->thunderCount() << "\naudio_volume=" << view_.volume << '\n';
            const auto air=simulation_.weather.sample(explorer_.up()); const auto water=simulation_.weather.budget();
            const auto synoptic=simulation_.global.sample(explorer_.up());const auto globalWater=simulation_.global.budget();
            out << "global_enabled=" << simulation_.global.enabled() << "\nglobal_elapsed_s=" << simulation_.global.elapsed()
                << "\nglobal_steps=" << simulation_.global.steps() << "\nglobal_systems=" << simulation_.global.storms().size()
                << "\nglobal_slp_pa=" << synoptic.pressure << "\nglobal_wind10_m_s=" << length(synoptic.velocity)
                << "\nglobal_convection=" << synoptic.convection << "\nglobal_cloud_kg_m2=" << synoptic.cloud
                << "\nglobal_stored_kg=" << globalWater.storedKg << "\nglobal_water_relative_error=" << globalWater.residualKg()/globalWater.initialKg
                << "\nweather_layer=" << weatherLayerName(view_.weatherLayer) << "\nstorm_markers=" << renderer_->stormMarkerCount()
                << "\nrain_streaks=" << renderer_->rainCount() << "\nlightning_segments=" << renderer_->lightningCount()
                << "\nrain_mm_h=" << air.rainRate*3600 << "\nsynoptic_exchange_kg=" << water.synopticExchangeKg << '\n';
            out << "weather_time_s=" << simulation_.weather.seconds() << "\nwind_m_s=" << length(air.velocity)
                << "\nwind_east_m_s=" << air.wind.east << "\nwind_north_m_s=" << air.wind.north
                << "\nrelative_humidity=" << air.humidity << "\ncloud_water_kg_m2=" << air.cloudWater
                << "\nwater_stored_kg=" << water.storedKg << "\nwater_budget_error_kg=" << water.residualKg() << '\n';
            const auto runoff=simulation_.water.budget(); const auto ground=simulation_.water.sample(explorer_.up());
            const auto liquid=liquidAt(world_,&simulation_.water,&simulation_.motion,explorer_.up());
            const double diveDepth=liquid.present ? std::max(0.0,liquid.level-explorer_.altitude()) : 0;
            out << "swimming=" << explorer_.swimming() << "\nunderwater=" << explorer_.underwater()
                << "\nwater_surface_m=" << liquid.level << "\nliquid_depth_m=" << liquid.depth << "\neye_depth_m=" << diveDepth
                << "\nwater_pressure_Pa=" << waterPressure(world_.sample(explorer_.up(),view_.seconds).pressure,diveDepth,liquid.ocean,world_.config().gravity)
                << "\nwave_hs_m=" << simulation_.motion.significantHeight() << "\nwave_period_s=" << simulation_.motion.meanWavePeriod() << "\nwave_time_s=" << simulation_.motion.seconds()
                << "\nwater_wind_m_s=" << length(simulation_.motion.forcingWind())
                << "\nwater_wind_experiment_m_s=" << simulation_.motion.windExperiment().value_or(-1)
                << "\ncurrent_east_m_s=" << dot(liquid.current,east(explorer_.up()))
                << "\ncurrent_north_m_s=" << dot(liquid.current,north(explorer_.up())) << '\n';
            double maximumDepth=0,maximumChange=0; std::size_t wetCells=0;
            for(const auto& c:simulation_.water.grid().cells) if(!c.sea && !c.masked) {
                maximumDepth=std::max(maximumDepth,c.water); maximumChange=std::max(maximumChange,std::abs(c.soil-c.initialSoil));
                if(c.water>0.001) ++wetCells;
            }
            out << "runoff_steps=" << simulation_.water.steps() << "\nexperiment_rain_mm_h=" << simulation_.rainExperiment()
                << "\nwater_triangles=" << renderer_->waterCount() << "\nwater_tracers=" << view_.waterTracers
                << "\nwater_depth_m=" << ground.depth << "\nmaximum_depth_m=" << maximumDepth << "\nwet_cells=" << wetCells
                << "\nmaximum_bed_change_m=" << maximumChange << "\nrunoff_rain_m3=" << runoff.rainM3
                << "\nrunoff_stored_m3=" << runoff.storedWaterM3 << "\nrunoff_boundary_m3=" << runoff.boundaryM3
                << "\nrunoff_water_error_m3=" << runoff.waterResidual() << "\nrunoff_solid_error_kg=" << runoff.solidResidual()
                << "\neroded_kg=" << runoff.erodedKg << "\ndeposited_kg=" << runoff.depositedKg << '\n';
            const auto& phenomenon=renderer_->phenomena();double distantFlash=0;for(const auto& f:phenomenon.flashes) distantFlash+=f.intensity;
            out << "phenomena_enabled=" << phenomenon.enabled << "\nphenomenon=" << phenomenonName(view_.phenomenon)
                << "\nrainbow=" << phenomenon.rainbow << "\nhalo=" << phenomenon.halo << "\npillar=" << phenomenon.pillar
                << "\naurora=" << phenomenon.aurora << "\ndistant_lightning=" << distantFlash << "\nfog=" << phenomenon.fog << "\ndust=" << phenomenon.dust
                << "\nphenomena_visibility_m=" << phenomenon.visibility << "\noptical_triangles=" << renderer_->opticalTriangles() << "\ndust_particles=" << renderer_->dustCount()
                << "\nmagnetic_latitude_deg=" << degrees(phenomenon.magneticLatitude) << "\ndew_point_K=" << phenomenon.dewPointK << '\n';
            const auto frozen=simulation_.water.snow.sample(explorer_.up());const auto snowBudget=simulation_.water.snow.budget();
            const auto snowAir=simulation_.water.snow.atmosphere(world_,simulation_.weather,explorer_.up(),world_.surface(explorer_.up()));
            out << "snow_depth_m=" << frozen.depth << "\nsnow_swe_mm=" << frozen.swe*1000 << "\nsnow_particles=" << renderer_->snowCount()
                << "\nsnow_coarse_particles=" << renderer_->coarseSnowCount() << "\nsnow_blowing_particles=" << renderer_->blowingSnowCount()
                << "\nsnow_steps=" << simulation_.water.snow.steps() << "\nsnowfall_mm_h=" << snowAir.fallingMmH
                << "\nsnow_visibility_m=" << snowAir.visibility << "\nsnow_melt_m3=" << snowBudget.meltM3
                << "\nsnow_transport_m3=" << snowBudget.redistributedM3 << "\nsnow_budget_residual_m3=" << snowBudget.residual()
                << "\nsnow_experiment=" << snowExperimentName(simulation_.water.snow.experiment()) << '\n';
            const auto deer=simulation_.fauna.visible(explorer_.up());std::array<unsigned,5> activities{};double nearestDeer=1e30;unsigned herds=0;
            for(const auto& d:deer) {++activities[static_cast<unsigned>(d.activity)];nearestDeer=std::min(nearestDeer,length(d.up-explorer_.up())*world_.config().radius);}
            for(const auto& h:simulation_.fauna.herds()) if(h.active) ++herds;
            out << "fauna_seconds=" << simulation_.fauna.elapsed() << "\nfauna_steps=" << simulation_.fauna.steps()
                << "\ndeer_visible=" << renderer_->deerCount() << "\ndeer_nearby=" << deer.size() << "\ndeer_herds=" << herds
                << "\ndeer_nearest_m=" << (deer.empty() ? -1 : nearestDeer) << '\n';
            for(unsigned i=0;i<activities.size();++i) out << "deer_activity_" << i << '=' << activities[i] << '\n';
            for(unsigned i=0;i<moduleCount;++i) out << moduleNames[i] << '=' << world_.modules().enabled(static_cast<Module>(i)) << '\n';
            RECT windowRect{};GetWindowRect(window_,&windowRect);
            out << "gamma=" << view_.gamma << "\nbrightness=" << view_.brightness << "\ntone_backend=" << renderer_->toneBackend()
                << "\nsaves=" << saves_ << "\nloads=" << loads_ << "\nlast_save_slot=" << lastSaveSlot_ << "\nlast_load_slot=" << lastLoadSlot_
                << "\nauto_loaded=" << autoLoaded_ << "\nauto_saved=" << autoSaved_ << "\nauto_save_blocked=" << autoSaveBlocked_ << "\nrecovered_save=" << recoveredSave_
                << "\nstate_warning=" << stateWarning_ << "\nwindow_x=" << windowRect.left << "\nwindow_y=" << windowRect.top
                << "\nwindow_width=" << windowRect.right-windowRect.left << "\nwindow_height=" << windowRect.bottom-windowRect.top
                << "\nheading=" << explorer_.heading() << "\npitch=" << explorer_.pitch() << '\n';
            if(!out) throw std::runtime_error("Cannot write smoke report");
        }
        return 0;
    }
private:
    Preferences currentPreferences() const {
        Preferences p;p.modules=world_.modules();p.grid=view_.surfaceStyle==SurfaceStyle::Grid;
        p.interfaceVisible=view_.interfaceVisible;p.volume=static_cast<unsigned>(std::lround(view_.volume*100));
        p.crosshair=view_.crosshair;p.surfaceInfo=view_.surfaceInfo;
        p.sky=view_.skyEnabled;p.shadows=view_.shadowsEnabled;p.gamma=view_.gamma;p.brightness=view_.brightness;
        p.seed=options_.preferences.seed;return p;
    }
    void endGlobeDrag() {
        globeDragging_=false;globeClick_.reset();
        if(!view_.captured && GetCapture()==window_) ReleaseCapture();
    }
    void modalAction(const std::function<void()>& action) {
        endGlobeDrag();captureMouse(false);
        if(audio_) audio_->update(soundSampler_.sample(world_,simulation_,explorer_,view_.volume,true,view_.globe));
        try {action();}
        catch(const std::exception& error) {MessageBoxA(window_,error.what(),"PlanetLab",MB_OK|MB_ICONERROR);}
        resetFrameClock_=true;
    }
    void applyDisplay(const Preferences& next) {
        view_.surfaceStyle=next.grid ? SurfaceStyle::Grid : SurfaceStyle::Natural;
        view_.interfaceVisible=next.interfaceVisible;view_.volume=next.volume/100.0;
        view_.crosshair=next.crosshair;view_.surfaceInfo=next.surfaceInfo;
        view_.skyEnabled=next.sky;view_.shadowsEnabled=next.shadows;view_.gamma=next.gamma;view_.brightness=next.brightness;
    }
    SessionState sessionState() const {
        SessionState state;state.seconds=view_.seconds;state.timeScale=view_.timeScale;state.phenomenonEpoch=view_.phenomenonEpoch;
        state.paused=view_.paused;state.globe=view_.globe;state.help=view_.help;state.headlamp=view_.headlamp;
        state.windTracers=view_.windTracers;state.waterTracers=view_.waterTracers;state.floraInfo=view_.floraInfo;state.faunaInfo=view_.faunaInfo;
        state.weatherLayer=static_cast<unsigned>(view_.weatherLayer);state.phenomenon=view_.phenomenon;
        state.globeOutward=view_.globeCamera.outward;state.globeUp=view_.globeCamera.up;return state;
    }
    bool slotExists(unsigned slot) const {
        const auto path=slotPath(options_.saveDirectory,slot);auto backup=path;backup+=L".bak";
        return std::filesystem::is_regular_file(path) || std::filesystem::is_regular_file(backup);
    }
    void notice(std::string text) {view_.notice=std::move(text);noticeUntil_=std::chrono::steady_clock::now()+std::chrono::seconds(5);}
    void saveGame(unsigned slot) {
        saveState(slotPath(options_.saveDirectory,slot),world_,explorer_,simulation_,sessionState());
        ++saves_;lastSaveSlot_=static_cast<int>(slot);resetFrameClock_=true;
        notice(slot==quickSlot ? "QUICK SAVE COMPLETE" : slot==autoSlot ? "AUTO SAVE COMPLETE" : "SAVED: SLOT "+std::to_string(slot+1));
    }
    void loadGame(unsigned slot) {
        auto next=loadState(slotPath(options_.saveDirectory,slot));
        endGlobeDrag();captureMouse(false);
        world_=std::move(next->world);explorer_=std::move(next->explorer);simulation_=std::move(next->simulation);
        restoreSession(*next,slot);
    }
    void restoreSession(const LoadedState& loaded,unsigned slot) {
        view_.hands=HandMode::Lowered;
        const auto& state=loaded.session;view_.seconds=state.seconds;view_.timeScale=state.timeScale;view_.phenomenonEpoch=state.phenomenonEpoch;
        view_.paused=state.paused;view_.globe=state.globe;view_.help=state.help;view_.headlamp=state.headlamp;
        view_.windTracers=state.windTracers;view_.waterTracers=state.waterTracers;view_.floraInfo=state.floraInfo;view_.faunaInfo=state.faunaInfo;
        view_.weatherLayer=static_cast<WeatherLayer>(state.weatherLayer);view_.phenomenon=state.phenomenon;
        view_.globeCamera.outward=state.globeOutward;view_.globeCamera.up=state.globeUp;
        if(renderer_) renderer_->invalidate();
        ++loads_;lastLoadSlot_=static_cast<int>(slot);resetFrameClock_=true;autoSaveBlocked_=false;recoveredSave_=loaded.recovered;
        notice(loaded.recovered ? "LOADED PREVIOUS BACKUP" : "WORLD RESTORED");
    }
    void autosave(bool quiet=false) {
        if(autoSaved_ || autoSaveBlocked_ || options_.noAutosave || (options_.frames && !options_.resumeExplicit))return;
        try {saveGame(autoSlot);autoSaved_=true;}
        catch(const std::exception& error) {
            stateWarning_=error.what();
            if(!quiet && !options_.frames) MessageBoxW(window_,L"Не удалось записать автосохранение. Предыдущие сохранения оставлены на диске.",L"PlanetLab — Автосохранение",MB_OK|MB_ICONWARNING);
        }
    }
    SettingsResult openSettings() {
        ++settingsOpened_;const auto initial=currentPreferences();auto committed=initial;SettingsActions actions;
        actions.preview=[&](const Preferences& next) {
            applyDisplay(next);
            const auto eyeWater=liquidAt(world_,&simulation_.water,&simulation_.motion,explorer_.up());
            renderer_->draw(world_,explorer_,simulation_,view_,eyeWater);SwapBuffers(dc_);
        };
        actions.commit=[&](const Preferences& next,double rate) {
            savePreferences(options_.settingsPath,next);
            for(const auto module:{Module::Terrain,Module::Landforms,Module::Caves,Module::Rivers,Module::InlandWaters})
                if(next.modules.enabled(module)!=world_.modules().enabled(module)) explorer_.clearOpponent();
            committed=next;world_.modules()=next.modules;applyDisplay(next);
            simulation_.advance(world_,explorer_.up(),0);
            view_.timeScale=std::min(rate,maximumTimeScale(next.modules));
            renderer_->invalidate();++settingsSaved_;
        };
        actions.slot=[&](unsigned slot){return describeSlot(options_.saveDirectory,slot);};
        actions.save=[&](unsigned slot){saveGame(slot);};
        actions.load=[&](unsigned slot){loadGame(slot);applyDisplay(committed);};
        actions.experiments=experiments();actions.resetExperiments=[this]{resetExperiments();};
        actions.maximumTimeScale=[this](const Modules& modules){return maximumTimeScale(modules);};
        actions.timeScale=view_.timeScale;
        const auto result=settingsDialog(window_,initial,actions);
        if(result==SettingsResult::Cancelled) applyDisplay(committed);
        return result;
    }
    void openPause() {
        const bool recapture=view_.captured;
        modalAction([&] {
            for(;;) {
                switch(pauseMenu(window_)) {
                case PauseChoice::Resume:return;
                case PauseChoice::Main:returnToMenu_=true;running_=false;return;
                case PauseChoice::Settings:
                    const auto result=openSettings();
                    if(result==SettingsResult::Loaded || result==SettingsResult::Experiment) return;
                    break;
                }
            }
        });
        if(running_ && recapture && !view_.globe) captureMouse(true);
    }
    void globeTravel(int x,int y) {
        if(globeHudHit(view_,x,y)) return;
        const auto target=view_.globeCamera.pick(x,y,view_.width,view_.height);if(!target) return;
        modalAction([&] {
            ++teleportRequests_;
            std::wostringstream text;text << std::fixed << std::setprecision(4)
                << L"Исследователь будет перенесён в выбранную точку.\n\nШирота: " << degrees(latitude(*target))
                << L"°\nДолгота: " << degrees(longitude(*target)) << L"°\n"
                << (world_.climatology(*target).ocean ? L"Место: океан. Вы окажетесь у поверхности воды." : L"Место: суша. Вы окажетесь на поверхности.")
                << L"\n\nПродолжить перемещение?";
            if(MessageBoxW(window_,text.str().c_str(),L"PlanetLab — Перемещение",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES) return;
            simulation_.advance(world_,*target,0);explorer_.flying=false;explorer_.teleport(world_,*target,&simulation_.water);
            orientLanding();view_.globe=false;renderer_->invalidate();++teleportsConfirmed_;
        });
    }
    bool visitStorm(StormKind kind) {
        if(!simulation_.global.strongest(kind)) return false;
        const auto p=simulation_.global.observation(kind);
        explorer_.teleport(world_,p);simulation_.advance(world_,p,0);explorer_.teleport(world_,p,&simulation_.water);
        double heading=pi/2,pitch=kind==StormKind::Thunderstorm ? 12. : -3.;
        if(world_.climatology(p).ocean) {
            const double hs=simulation_.motion.significantHeight();
            const auto wind=simulation_.motion.forcingWind();
            explorer_.flying=true;const double speed=explorer_.flightSpeed;
            explorer_.flightSpeed=clamp(8.+.48*hs,10.,22.);
            explorer_.update(world_,{0,0,1,false,false},1,&simulation_.water,&simulation_.motion);explorer_.flightSpeed=speed;
            if(hs>.8 && length(wind)>.5) {
                heading=std::atan2(-dot(wind,east(p)),-dot(wind,north(p)))+radians(15);
                pitch=-8;
            }
        }
        explorer_.look(heading-explorer_.heading(),radians(pitch)-explorer_.pitch());
        view_.globe=false;noon();if(renderer_) renderer_->invalidate();return true;
    }
    void visitPhenomenon(Phenomenon kind) {
        if(kind==Phenomenon::Natural) {view_.phenomenon=kind;return;}
        const auto site=findPhenomenon(world_,kind,view_.seconds);
        explorer_.flying=false;explorer_.teleport(world_,site.position);
        simulation_.advance(world_,site.position,0);explorer_.teleport(world_,site.position,&simulation_.water);
        view_.seconds=site.seconds;simulation_.setClock(site.seconds);
        explorer_.look(std::atan2(dot(site.look,east(site.position)),dot(site.look,north(site.position))),std::asin(clamp(dot(site.look,site.position),-1.,1.)));
        view_.phenomenon=kind;view_.phenomenonEpoch=view_.seconds;view_.globe=false;
        if(renderer_) renderer_->invalidate();
    }
    void visitSnow(SnowExperiment experiment) {
        const auto p=findSnowfield(world_,world_.findLand(),view_.seconds);
        explorer_.flying=false;explorer_.teleport(world_,p);simulation_.water.snow.setObserved(true);
        simulation_.advance(world_,p,0);simulation_.water.snow.setExperiment(experiment);
        explorer_.teleport(world_,p,&simulation_.water);explorer_.look(0,radians(-8));
        view_.globe=false;noon();if(renderer_) renderer_->invalidate();
    }
    void visitDeer() {
        const auto site=findDeerHabitat(world_,world_.findLand());
        if(!simulation_.fauna.focus(world_,site)) throw std::runtime_error("Deer habitat has insufficient clear ground for the herd");
        Vec3 observation=site.home;double best=1e30;
        for(int i=0;i<24;++i) {
            const auto axis=east(site.home)*std::cos(tau*i/24)+north(site.home)*std::sin(tau*i/24);
            const auto p=normalized(site.home+axis*(65/world_.config().radius));const double bed=world_.elevation(p);
            if(world_.surface(p)>bed+.1) continue;
            double score=std::abs(bed-world_.elevation(site.home))*.05;
            for(int j=1;j<8;++j) {
                const double t=j/8.;const auto q=normalized(p*(1-t)+site.home*t);
                score+=std::max(0.,world_.elevation(q)-mix(bed+1.75,world_.elevation(site.home)+.7,t))*100;
            }
            if(score<best) {best=score;observation=p;}
        }
        explorer_.flying=false;explorer_.teleport(world_,observation);simulation_.advance(world_,observation,0);
        explorer_.teleport(world_,observation,&simulation_.water);const auto look=normalized(site.home-observation);
        const double bearing=std::atan2(dot(look,east(observation)),dot(look,north(observation)));
        explorer_.look(bearing,std::atan2(world_.elevation(site.home)+.8-explorer_.altitude(),65));
        view_.globe=false;view_.faunaInfo=true;noon();if(renderer_) renderer_->invalidate();
        simulation_.fauna.advance(world_,observation,0,explorer_.altitude(),true,false);
    }
    void visitMeadow() {
        if(!world_.modules().enabled(Module::Biomes) || !world_.modules().enabled(Module::SurfaceDetail))
            throw std::runtime_error("Для посещения луга включите модули «Биомы» и «Детали поверхности».");
        const auto place=findMeadow(world_);explorer_.teleport(world_,place.position);simulation_.advance(world_,place.position,0);
        explorer_.teleport(world_,place.position,&simulation_.water);const auto look=normalized(place.lookToward-place.position);
        explorer_.look(std::atan2(dot(look,east(place.position)),dot(look,north(place.position))),radians(-31));
        view_.globe=false;view_.floraInfo=true;noon();if(renderer_) renderer_->invalidate();
    }
    void visitStones(StoneVisit kind) {
        const auto place=findFieldstone(world_,kind);const auto p=place.position;
        explorer_.flying=false;explorer_.teleport(world_,p);simulation_.advance(world_,p,0);explorer_.teleport(world_,p,&simulation_.water);
        const auto delta=(place.target.up-p)*world_.config().radius;
        const double pitch=std::atan2(place.target.elevation+.46*place.target.height-explorer_.altitude(),length(delta));
        explorer_.look(std::atan2(dot(delta,east(p)),dot(delta,north(p))),pitch);
        view_.globe=false;view_.floraInfo=false;view_.faunaInfo=false;noon();
        if(renderer_) renderer_->invalidate();
        if(window_) notice(std::string(rockName(place.target.lithology))+"  /  "+
            (kind==StoneVisit::Pile ? std::to_string(place.members)+" stones" : kind==StoneVisit::Moss ? "mossy boulder" : "dry boulder"));
    }
    void visitForest(Biome kind) {
        const auto place=findForest(world_,kind,view_.seconds);explorer_.flying=false;explorer_.teleport(world_,place.position);
        simulation_.advance(world_,place.position,0);explorer_.teleport(world_,place.position,&simulation_.water);
        const auto look=normalized(place.lookToward-place.position);
        explorer_.look(std::atan2(dot(look,east(place.position)),dot(look,north(place.position))),radians(18));
        view_.globe=false;view_.floraInfo=true;view_.faunaInfo=false;noon();if(renderer_) renderer_->invalidate();
    }
    void visitGrove() {
        const auto place=findGrove(world_);
        explorer_.teleport(world_,place.position);simulation_.advance(world_,place.position,0);
        explorer_.teleport(world_,place.position,&simulation_.water);
        const auto look=normalized(place.lookToward-place.position);
        explorer_.look(std::atan2(dot(look,east(place.position)),dot(look,north(place.position))),radians(3));
        view_.globe=false;noon();if(renderer_) renderer_->invalidate();
    }
    void visitRiver(RiverKind kind,bool inWater=false) {
        if(!world_.modules().enabled(Module::Rivers))
            throw std::runtime_error("Для посещения реки включите модули «Реки» и «Рельеф».");
        RiverSite place;
        try {place=world_.waterNetwork()->find(kind,explorer_.up());}
        catch(const std::runtime_error&) {
            throw std::runtime_error("В этой области подходящий берег не найден. Выберите другой тип реки.");
        }
        const auto p=inWater ? place.center : place.bank;
        explorer_.teleport(world_,p);simulation_.advance(world_,p,0);explorer_.teleport(world_,p,&simulation_.water);
        const auto look=kind==RiverKind::Island ? normalized(place.island-p) :
            normalized(place.center-place.bank+place.downstream*(place.width/world_.config().radius));
        const double pitch=kind==RiverKind::Island ? std::atan2(world_.elevation(place.island)-explorer_.altitude(),
            length(place.island-p)*world_.config().radius) : radians(-8);
        explorer_.look(std::atan2(dot(look,east(p)),dot(look,north(p))),pitch);
        view_.globe=false;view_.floraInfo=false;noon();if(renderer_) renderer_->invalidate();
    }
    double maximumTimeScale(const Modules& modules) const {
        if(explorer_.swimming()) return 1;
        if(modules.enabled(Module::Fauna) || modules.enabled(Module::Snow)) return 120;
        if(modules.enabled(Module::WaterMotion) || modules.enabled(Module::Ice)) return 120;
        if(modules.enabled(Module::Hydrology)) return Hydrology::maximumTimeScale;
        return modules.enabled(Module::Wind) ? Weather::maximumTimeScale : 86400.0;
    }
    void visitCoast(bool offshore=false) {
        const auto place=world_.findCoast(); const auto p=offshore ? place.lookToward : place.position;
        explorer_.teleport(world_,p); simulation_.advance(world_,p,0); explorer_.teleport(world_,p,&simulation_.water);
        const auto look=normalized(place.lookToward-place.position);
        explorer_.look(std::atan2(dot(look,east(p)),dot(look,north(p))),radians(-5));
        view_.globe=false; noon(); if(renderer_) renderer_->invalidate();
    }
    void visitLandmark(Landform type,bool submerged=false,std::optional<CaveEntrance> entrance={}) {
        if(entrance && !world_.modules().enabled(Module::Caves)) throw std::runtime_error("Для посещения входа включите модули «Формы рельефа» и «Пещеры».");
        auto site=entrance ? world_.caveSite(explorer_.up()) : std::optional<CaveSite>{};
        Landmark place;
        if(site && site->karst) place={site->directionAt(0,-95),site->directionAt(0,40),Landform::Karst};
        else {
            place=world_.findLandmark(type,world_.findLand());
            if(type==Landform::Karst) site=world_.caveSite(place.position);
        }
        double cavePitch=-3;
        if(site && site->karst && type==Landform::Karst) {
            const auto entry=entrance.value_or(CaveEntrance::Hillside);
            if(entry==CaveEntrance::Doline) {
                const auto mouth=site->karst->doline;
                place.position=site->directionAt(mouth.x-19,mouth.z+6);
                place.lookToward=site->directionAt(mouth.x+13,mouth.z+3);cavePitch=-13;
            } else if(entry==CaveEntrance::Shaft) {
                const auto lip=shaftRope(*site).points.front();
                const auto shaft=site->karst->shaft;
                place.position=site->directionAt(lip.x,lip.z);
                place.lookToward=site->directionAt(shaft.x,shaft.z);cavePitch=-25;
            }
        }
        if(submerged && inlandLandform(type)) {
            if(const auto patch=world_.landscape()->patch(place.position)) place.position=patch->anchor;
        }
        explorer_.teleport(world_,place.position); simulation_.advance(world_,explorer_.up(),0);
        explorer_.teleport(world_,place.position,&simulation_.water);
        const Vec3 look=normalized(place.lookToward-place.position*dot(place.lookToward,place.position));
        const double bearing=std::atan2(dot(look,east(place.position)),dot(look,north(place.position)));
        const double distance=length(place.lookToward-place.position)*world_.config().radius;
        const double rise=world_.elevation(place.lookToward)-explorer_.altitude()-distance*distance/(2*world_.config().radius);
        const double pitch=(type==Landform::Karst || type==Landform::Grotto) ? radians(cavePitch) : clamp(std::atan2(rise,std::max(1.0,distance))*0.65,radians(-45),radians(30));
        explorer_.look(bearing,pitch);
        view_.globe=false; noon(); if(renderer_) renderer_->invalidate();
    }
    void orientLanding() {
        const Vec3 up=explorer_.up();
        double best=1e20,bearing=0;
        for(int i=0;i<32;++i) {
            const double angle=tau*i/32;
            const Vec3 forward=north(up)*std::cos(angle)+east(up)*std::sin(angle);
            double obstruction=-1e20;
            for(const double distance:{300.,2000.,12000.}) {
                const auto p=normalized(up+forward*(distance/world_.config().radius));
                obstruction=std::max(obstruction,(world_.surface(p)-explorer_.altitude())/distance);
            }
            if(obstruction<best) { best=obstruction; bearing=angle; }
        }
        explorer_.look(bearing,-radians(3));
    }
    void setSkyScene(SkyScene scene) {
        view_.seconds=skySceneTime(world_.config(),explorer_.up(),view_.seconds,scene);
        simulation_.setClock(view_.seconds);
        if(renderer_) renderer_->clockChanged();
    }
    void noon() {
        const double start=std::floor(view_.seconds/86400)*86400;
        double best=-2, bestTime=start;
        for(int i=0;i<288;++i) {
            const double time=start+i*300;
            const double elevation=dot(explorer_.up(),orbit(world_.config(),time).sunDirection);
            if(elevation>best) { best=elevation; bestTime=time; }
        }
        view_.seconds=bestTime;
        simulation_.setClock(bestTime);
        if(renderer_) renderer_->invalidate();
    }
    bool swordReady() const {
        return view_.captured && !view_.globe && view_.hands==HandMode::Sword && explorer_.handsFree()
            && renderer_ && renderer_->explorerPainter().pose().gear.phase==1;
    }
    void captureMouse(bool captured) {
        if(!captured) {descentKey_={};swordActions_={};view_.swordMotion={};}
        if(captured==view_.captured) return;
        view_.captured=captured;
        if(captured) {
            SetCapture(window_);
            RECT rect; GetClientRect(window_,&rect);
            POINT top{rect.left,rect.top},bottom{rect.right,rect.bottom};
            ClientToScreen(window_,&top); ClientToScreen(window_,&bottom);
            RECT screen{top.x,top.y,bottom.x,bottom.y}; ClipCursor(&screen);
            ShowCursor(FALSE);
        } else { if(GetCapture()==window_) ReleaseCapture(); ClipCursor(nullptr); ShowCursor(TRUE); }
    }
    void resetExperiments() {
        simulation_.resetExperiments();
        explorer_.clearOpponent();
        view_.phenomenon=Phenomenon::Natural;view_.phenomenonEpoch=0;
        view_.windTracers=false;view_.waterTracers=false;view_.faunaInfo=false;view_.floraInfo=false;
        view_.weatherLayer=WeatherLayer::Clouds;view_.timeScale=1;view_.paused=false;
        simulation_.advance(world_,explorer_.up(),0);renderer_->invalidate();
        notice("Natural conditions restored");
    }
    std::vector<ExperimentButton> experiments() {
        std::vector<ExperimentButton> items;
        items.push_back({L"Время и освещение",view_.paused ? L"Запустить часы мира" : L"Остановить часы мира",[this]{view_.paused=!view_.paused;}});
        items.push_back({L"Время и освещение",L"Местный полдень",[this]{noon();}});
        addChoices<SkyScene>(items,L"Время и освещение",{{L"День",SkyScene::Day},{L"Сумерки",SkyScene::Dusk},
            {L"Лунная ночь",SkyScene::Moonlit},{L"Безлунная ночь",SkyScene::Moonless}},[this](auto scene){setSkyScene(scene);});
        addChoices<Phenomenon>(items,L"Атмосферные явления",{{L"Радуга",Phenomenon::Rainbow},{L"Гало",Phenomenon::Halo},
            {L"Световой столб",Phenomenon::Pillar},{L"Полярное сияние",Phenomenon::Aurora},{L"Дальние молнии",Phenomenon::DistantLightning},
            {L"Туман",Phenomenon::Fog},{L"Пыль",Phenomenon::Dust},{L"Естественные явления",Phenomenon::Natural}},[this](auto p){visitPhenomenon(p);});
        addChoices<StormKind>(items,L"Штормы и дождь",{{L"Тропический циклон",StormKind::Hurricane},{L"Внетропический циклон",StormKind::Cyclone},
            {L"Гроза",StormKind::Thunderstorm}},[this](auto storm){if(!visitStorm(storm)) throw std::runtime_error("No active storm of this kind on the planet");});
        addChoices<double>(items,L"Штормы и дождь",{{L"Морось 0,8 мм/ч",.8},{L"Дождь 30 мм/ч",30},{L"Ливень 80 мм/ч",80},{L"Естественные осадки",0}},
            [this](double rain){simulation_.setRainExperiment(rain);});
        addChoices<double>(items,L"Ветер и течения",{{L"Ветер 8 м/с",8},{L"Ветер 16 м/с",16},{L"Ветер 32 м/с",32}},
            [this](double wind){simulation_.motion.setWindExperiment(wind);});
        items.push_back({L"Ветер и течения",L"Естественный ветер",[this]{simulation_.motion.setWindExperiment(std::nullopt);}});
        items.push_back({L"Ветер и течения",view_.windTracers ? L"Скрыть частицы ветра" : L"Показать частицы ветра",[this]{view_.windTracers=!view_.windTracers;}});
        items.push_back({L"Ветер и течения",view_.waterTracers ? L"Скрыть маркеры течений" : L"Показать маркеры течений",[this]{view_.waterTracers=!view_.waterTracers;}});
        addChoices<SnowExperiment>(items,L"Снег и лёд",{{L"Мелкий снег",SnowExperiment::Fine},{L"Крупный снег",SnowExperiment::Large},
            {L"Метель",SnowExperiment::Blizzard},{L"Позёмка",SnowExperiment::Drifting},{L"Оттепель",SnowExperiment::Thaw}},
            [this](auto mode){visitSnow(mode);});
        items.push_back({L"Снег и лёд",L"Естественный снег",[this]{simulation_.water.snow.setExperiment(SnowExperiment::Natural);}});
        addChoices<IceExperiment>(items,L"Снег и лёд",{{L"Замерзание воды",IceExperiment::Freeze},{L"Таяние льда",IceExperiment::Thaw},
            {L"Естественное оледенение",IceExperiment::Natural}},[this](auto mode) {
                if(!world_.modules().enabled(Module::Ice)) throw std::runtime_error("Enable Ice and Climate in Settings");
                if(mode!=IceExperiment::Natural && simulation_.water.iceExperiment()==IceExperiment::Natural) {
                    const auto& cells=simulation_.water.grid().cells;
                    if(std::none_of(cells.begin(),cells.end(),[](const auto& c){return c.sea || c.reservoir || c.water>.01;})) visitLandmark(Landform::Pond);
                }
                simulation_.water.setIceExperiment(mode);renderer_->invalidate();
            });
        items.push_back({L"Снег и лёд",L"Теплообмен льда за сутки",[this]{
            if(!world_.modules().enabled(Module::Ice)) throw std::runtime_error("Enable Ice and Climate in Settings");
            simulation_.water.previewIce(world_,simulation_.weather,86400);renderer_->invalidate();
        }});
        addChoices<RiverKind>(items,L"Речные долины",{{L"Ручей",RiverKind::Stream},{L"Малая река",RiverKind::Small},{L"Средняя река",RiverKind::River},
            {L"Крупная река",RiverKind::Major},{L"Полноводная река",RiverKind::Great},{L"Речной остров",RiverKind::Island}},[this](auto kind){visitRiver(kind);});
        addChoices<Landform>(items,L"Берега и водоёмы",{{L"Болото",Landform::Wetland},{L"Пруд",Landform::Pond},{L"Озеро",Landform::Lake},
            {L"Залив",Landform::Bay},{L"Коса",Landform::Spit},{L"Береговой обрыв",Landform::Cliff},{L"Морской грот",Landform::Grotto}},[this](auto type){visitLandmark(type);});
        items.push_back({L"Берега и водоёмы",L"Океанский берег",[this]{visitCoast();}});
        addChoices<Landform>(items,L"Рельеф и пещеры",{{L"Горы",Landform::Mountains},{L"Горная долина",Landform::MountainValley},
            {L"Каньон",Landform::Canyon},{L"Ущелье",Landform::Gorge}},[this](auto kind){visitLandmark(kind);});
        addChoices<CaveEntrance>(items,L"Рельеф и пещеры",{{L"Пещера в склоне",CaveEntrance::Hillside},{L"Карстовая воронка",CaveEntrance::Doline},
            {L"Вертикальный колодец",CaveEntrance::Shaft}},[this](auto entrance){visitLandmark(Landform::Karst,false,entrance);});
        items.push_back({L"Рельеф и пещеры",L"Посадка на сушу",[this]{
            explorer_.flying=false;explorer_.teleport(world_,world_.findLand());simulation_.advance(world_,explorer_.up(),0);
            explorer_.teleport(world_,explorer_.up(),&simulation_.water);orientLanding();view_.globe=false;renderer_->invalidate();
        }});
        addChoices<StoneVisit>(items,L"Камни",{{L"Каменная россыпь",StoneVisit::Pile},{L"Валун со мхом",StoneVisit::Moss},{L"Сухой валун",StoneVisit::Dry}},
            [this](auto kind){visitStones(kind);});
        addChoices<Biome>(items,L"Леса и животные",{{L"Влажный умеренный лес",Biome::TemperateRainforest},{L"Джунгли",Biome::Rainforest},
            {L"Тайга",Biome::BorealForest},{L"Смешанный лес",Biome::Forest}},[this](auto kind){visitForest(kind);});
        items.push_back({L"Леса и животные",L"Луг",[this]{visitMeadow();}});
        items.push_back({L"Леса и животные",L"Роща",[this]{visitGrove();}});
        items.push_back({L"Леса и животные",L"Стадо оленей",[this]{visitDeer();}});
        addChoices<double>(items,L"Рост и наблюдения",{{L"Естественный рост",1},{L"Рост за день в секунду",86400},{L"Рост за 30 дней в секунду",2592000}},
            [this](double rate){simulation_.flora.setRate(rate);});
        items.push_back({L"Рост и наблюдения",L"Молодые растения",[this]{
            const double rate=simulation_.flora.rate(),day=simulation_.flora.calendarDay();simulation_.flora=Flora{};
            simulation_.flora.setYoung(true);simulation_.flora.setRate(rate);simulation_.flora.setCalendarDay(day);renderer_->invalidate();
        }});
        items.push_back({L"Рост и наблюдения",L"Сведения о растениях",[this]{view_.floraInfo=true;view_.faunaInfo=false;}});
        items.push_back({L"Рост и наблюдения",L"Сведения о животных",[this]{view_.floraInfo=false;view_.faunaInfo=true;}});
        items.push_back({L"Рост и наблюдения",L"Убрать сведения о видах",[this]{view_.floraInfo=false;view_.faunaInfo=false;}});
        addChoices<WeatherLayer>(items,L"Карты и геология",{{L"Облака",WeatherLayer::Clouds},{L"Давление",WeatherLayer::Pressure},{L"Ветер",WeatherLayer::Wind},
            {L"Реки",WeatherLayer::Rivers},{L"Течения",WeatherLayer::Currents},{L"Геологическая карта и разрез",WeatherLayer::Geology},{L"Убрать слой карты",WeatherLayer::Off}},
            [this](auto layer){view_.weatherLayer=layer;});
        return items;
    }

    void key(WPARAM key) {
        if(key==VK_ESCAPE) {openPause();return;}
        if(GetKeyState(VK_CONTROL)&0x8000) return;
        switch(key) {
        case VK_F4:
            if(explorer_.onCaveRope()) explorer_.toggleCaveRope(world_);
            explorer_.flying=!explorer_.flying;break;
        case VK_F2:case VK_F3:
            explorer_.flightSpeed=clamp(explorer_.flightSpeed*(key==VK_F3 ? 1.5 : 1./1.5),5.,20000.);break;
        case VK_TAB:
            endGlobeDrag();captureMouse(false);view_.globe=!view_.globe;
            if(view_.globe) view_.globeCamera.center(explorer_.up());
            else captureMouse(true);
            break;
        case VK_F5:
            try {saveGame(quickSlot);} catch(const std::exception& error) {modalAction([&]{throw std::runtime_error(error.what());});}
            break;
        case VK_F8:
            if(view_.globe) break;
            if(!explorer_.grounded() || !explorer_.handsFree()) notice("F8  /  Stand on the ground first");
            else if(!explorer_.placeOpponent(world_,&simulation_.water,&simulation_.flora))
                notice("F8  /  No clear ground ahead");
            else notice("F8  /  Passive opponent placed");
            break;
        case VK_F9: {
            const bool recapture=view_.captured;
            modalAction([&]{
                if(slotExists(quickSlot)) loadGame(quickSlot);
                else MessageBoxW(window_,L"Быстрый слот пока пуст. Нажмите F5, чтобы сохранить игру.",L"PlanetLab — Быстрая загрузка",MB_OK|MB_ICONINFORMATION);
            });
            if(recapture && !view_.globe) captureMouse(true);
            break;
        }
        case '1':case '2':case 'F':
            if(!view_.globe && explorer_.handsFree()) {
                if(key=='2') view_.hands=HandMode::Sword;
                else if(key=='1' || view_.hands==HandMode::Lowered) view_.hands=HandMode::Empty;
                else view_.hands=HandMode::Lowered;
                if(view_.hands!=HandMode::Sword) swordActions_.cancel();
            }
            break;
        case 'H':view_.help=!view_.help;break;
        case 'L':view_.headlamp=!view_.headlamp;break;
        case 'K':
            if(!view_.globe && explorer_.toggleCaveRope(world_)) notice(explorer_.onCaveRope() ? "SHAFT LINE  /  LEFT ALT down   SPACE up   K release" : "Shaft line released");
            break;
        }
    }
    static LRESULT CALLBACK procedure(HWND window,UINT message,WPARAM wParam,LPARAM lParam) {
        Application* app=reinterpret_cast<Application*>(GetWindowLongPtrW(window,GWLP_USERDATA));
        if(message==WM_NCCREATE) {
            const auto* create=reinterpret_cast<CREATESTRUCTW*>(lParam);
            app=static_cast<Application*>(create->lpCreateParams);
            SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(app));
        }
        if(!app) return DefWindowProcW(window,message,wParam,lParam);
        switch(message) {
            case WM_CLOSE: app->running_=false; return 0;
            case WM_QUERYENDSESSION: return TRUE;
            case WM_ENDSESSION: if(wParam) {app->autosave(true);app->running_=false;}return 0;
            case WM_SIZE:
                app->view_.width=std::max(1,static_cast<int>(LOWORD(lParam)));
                app->view_.height=std::max(1,static_cast<int>(HIWORD(lParam))); return 0;
            case WM_GETMINMAXINFO: {
                auto* info=reinterpret_cast<MINMAXINFO*>(lParam);
                info->ptMinTrackSize={std::min(960,app->initialLayout_.width),std::min(640,app->initialLayout_.height)}; return 0;
            }
            case WM_ACTIVATEAPP:
                app->focused_=wParam!=0;
                if(!wParam) {app->captureMouse(false);app->endGlobeDrag();}return 0;
            case WM_CAPTURECHANGED:
                app->globeDragging_=false;app->globeClick_.reset();
                if(app->view_.captured) app->captureMouse(false);
                return 0;
            case WM_LBUTTONDOWN:
                if(app->view_.globe) {
                    if(!app->globeDragging_) app->globeClick_=POINT{GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)};
                } else if(!app->view_.captured) app->captureMouse(true);
                else if(app->swordReady()) app->swordActions_.press(static_cast<std::uint32_t>(GetMessageTime()));
                return 0;
            case WM_LBUTTONUP: {
                if(app->swordReady()) app->swordActions_.release(static_cast<std::uint32_t>(GetMessageTime()));
                const auto start=app->globeClick_;app->globeClick_.reset();
                const int x=GET_X_LPARAM(lParam),y=GET_Y_LPARAM(lParam);
                if(app->view_.globe && !app->globeDragging_ && start && std::abs(x-start->x)<=4 && std::abs(y-start->y)<=4)
                    app->globeTravel(x,y);
                return 0;
            }
            case WM_RBUTTONDOWN:
                if(app->view_.globe) {
                    app->globeClick_.reset();app->globeDragging_=true;
                    app->globeMouse_={GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)};SetCapture(window);
                } else if(app->swordReady()) app->swordActions_.block(true);
                return 0;
            case WM_RBUTTONUP:
                if(app->view_.globe) app->endGlobeDrag();
                else app->swordActions_.block(false);
                return 0;
            case WM_MOUSEMOVE:
                if(app->globeDragging_) {
                    if(!(wParam&MK_RBUTTON)) {app->endGlobeDrag();return 0;}
                    const POINT point{GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)};
                    app->view_.globeCamera.drag(point.x-app->globeMouse_.x,point.y-app->globeMouse_.y);app->globeMouse_=point;
                }
                return 0;
            case WM_KEYDOWN:
            case WM_SYSKEYDOWN:
                if(wParam==VK_MENU && !(lParam&(1LL<<24))) {
                    if(app->view_.captured && !(lParam&(1LL<<30))) app->descentKey_.press(static_cast<std::uint32_t>(GetMessageTime()));
                    return 0;
                }
                if(wParam=='Z' && (lParam&(1LL<<29))) {
                    app->descentKey_.useForShortcut();
                    if(!(lParam&(1LL<<30))) app->view_.interfaceVisible=!app->view_.interfaceVisible;
                    return 0;
                }
                if(message==WM_KEYDOWN) {
                    if(!(lParam&(1LL<<30)) && app->renderer_) app->key(wParam);
                    return 0;
                }
                return DefWindowProcW(window,message,wParam,lParam);
            case WM_KEYUP:
            case WM_SYSKEYUP:
                if(wParam==VK_MENU && !(lParam&(1LL<<24))) {
                    app->descentKey_.release(static_cast<std::uint32_t>(GetMessageTime()));return 0;
                }
                return DefWindowProcW(window,message,wParam,lParam);
            case WM_SYSCHAR:return 0;
            case WM_SYSCOMMAND:
                if((wParam&0xfff0)==SC_KEYMENU) return 0;
                return DefWindowProcW(window,message,wParam,lParam);
            case WM_MOUSEWHEEL:return 0;
            case WM_INPUT: {
                if(app->view_.captured && !app->view_.globe) {
                    RAWINPUT input{}; UINT size=sizeof(input);
                    if(GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam),RID_INPUT,&input,&size,sizeof(RAWINPUTHEADER))==size && input.header.dwType==RIM_TYPEMOUSE && !(input.data.mouse.usFlags&MOUSE_MOVE_ABSOLUTE))
                        app->explorer_.look(input.data.mouse.lLastX*0.0022,-input.data.mouse.lLastY*0.0022);
                }
                return DefWindowProcW(window,message,wParam,lParam);
            }
            default: return DefWindowProcW(window,message,wParam,lParam);
        }
    }
    Options options_;
    World world_;
    Explorer explorer_;
    ViewState view_;
    Simulation simulation_;
    HWND window_=nullptr;
    HDC dc_=nullptr;
    HGLRC context_=nullptr;
    std::unique_ptr<Renderer> renderer_;
    SoundSceneSampler soundSampler_;
    std::unique_ptr<WavePlayer> audio_;
    WindowLayout initialLayout_{0,0,960,640};
    std::chrono::steady_clock::time_point noticeUntil_{};
    std::string stateWarning_;
    bool autoLoaded_=false,autoSaved_=false,autoSaveBlocked_=false,recoveredSave_=false;
    unsigned saves_=0,loads_=0;int lastSaveSlot_=-1,lastLoadSlot_=-1;
    bool running_=true,returnToMenu_=false;
    DescentKey descentKey_;
    SwordActions swordActions_;
    bool focused_=true;
    bool resetFrameClock_=false,globeDragging_=false;
    POINT globeMouse_{};
    std::optional<POINT> globeClick_;
    unsigned settingsOpened_=0,settingsSaved_=0,teleportRequests_=0,teleportsConfirmed_=0;
};
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int show) {
    SetProcessDPIAware();
    Options options;
    try {
        options=parseOptions();
        bool launcher=!options.resumeExplicit && !options.noResume && !options.worldOptions && !options.frames && !options.paused;
        for(;;) {
            std::unique_ptr<LoadedState> loaded;unsigned slot=autoSlot;
            if(launcher) {
                const auto remember=[&](std::uint64_t seed) {
                    if(seed!=options.preferences.seed || !std::filesystem::exists(options.settingsPath)) {
                        auto preferences=options.preferences;preferences.seed=seed;
                        savePreferences(options.settingsPath,preferences);
                        if(seed!=options.preferences.seed) ++options.menuSeedChanges;
                        options.preferences=preferences;
                    }
                    options.config.seed=seed;
                };
                const auto choice=mainMenu(options.preferences.seed,remember,options.saveDirectory,[&](unsigned selected){
                    loaded=loadState(slotPath(options.saveDirectory,selected));slot=selected;
                });
                if(choice==MainChoice::Exit) return 0;
            }
            {
                Application app(options,std::move(loaded),slot);
                const int code=app.run(instance,show,launcher);
                if(!app.returningToMenu()) return code;
            }
            Options fresh;fresh.settingsPath=options.settingsPath;fresh.saveDirectory=options.saveDirectory;
            fresh.noAutosave=options.noAutosave;fresh.report=options.report;
            readUserSettings(fresh);options=std::move(fresh);launcher=true;
        }
    } catch(const std::exception& error) {
        if(!options.report.empty()) { std::ofstream out(options.report); out << "status=error\nmessage=" << error.what() << '\n'; }
        if(options.frames==0) MessageBoxA(nullptr,error.what(),"PlanetLab",MB_OK|MB_ICONERROR);
        return 1;
    }
}
