#include "planet/hydrology.hpp"
#include "planet/stones.hpp"
#include "planet/sound.hpp"
#include "planet/rivers.hpp"
#include "planet/landscape.hpp"
#include "planet/phenomena.hpp"
#include "planet/lighting.hpp"
#include <charconv>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>

namespace {
double number(const std::string& text) {
    std::size_t used = 0;
    const double value = std::stod(text,&used);
    if (used != text.size() || !std::isfinite(value)) throw std::invalid_argument("Invalid number: " + text);
    return value;
}
}
int main(int argc, char** argv) {
    try {
        planet::Config config;
        double lat = 30, lon = 0, day = 79;
        std::optional<double> weatherSeconds,waterSeconds;
        std::optional<double> waterWind;
        double rainMmH=0;
        std::optional<planet::IceExperiment> iceMode;double iceHours=0;bool iceEnabled=true;
        bool floraOutput=false,youngFlora=false,grove=false,meadow=false;
        std::optional<double> floraDay;
        double growDays=0;
        double globalHours=0;
        bool globalOutput=false,globalEnabled=true;
        std::optional<planet::StormKind> storm;
        std::optional<planet::Landform> landmark;
        std::string mapPath;
        std::string audioPath;
        double audioSeconds=10,volume=.55;
        bool audioDurationSet=false,soundEnabled=true;
        bool sample = false,coast=false;
        bool lightingOutput=false;std::optional<planet::SkyScene> skyScene;
        bool geologyOutput=false;double rockDepth=0;
        bool riverOutput=false,riversEnabled=true,inlandEnabled=true;std::optional<planet::RiverKind> riverSite;
        bool deer=false,faunaEnabled=true,snowEnabled=true;std::optional<double> faunaSeconds,snowSeconds;
        std::optional<planet::SnowExperiment> snowSite;
        std::optional<planet::Biome> forestSite;std::optional<planet::StoneVisit> stones;
        std::optional<planet::Phenomenon> phenomenon;bool phenomenaEnabled=true;
        for (int i=1; i<argc; ++i) {
            const std::string arg = argv[i];
            const auto next = [&]() -> std::string {
                if (++i >= argc) throw std::invalid_argument("Missing value for " + arg);
                return argv[i];
            };
            if (arg == "--seed") {
                const auto value = next();
                const auto [end,error] = std::from_chars(value.data(),value.data()+value.size(),config.seed);
                if (error != std::errc{} || end != value.data()+value.size()) throw std::invalid_argument("Invalid seed");
            } else if (arg == "--sample") { lat = number(next()); lon = number(next()); sample = true; }
            else if(arg=="--lighting") lightingOutput=true;
            else if(arg=="--sky-scene") {
                skyScene=planet::skyScene(next());lightingOutput=true;
                if(!skyScene) throw std::invalid_argument("Sky scene must be day, dusk, moonlit or moonless");
            }
            else if(arg=="--geology") geologyOutput=true;
            else if(arg=="--rock-depth") {
                geologyOutput=true;rockDepth=number(next());
                if(rockDepth<0 || rockDepth>80000) throw std::invalid_argument("Rock sampling depth must be 0..80000 metres below ground");
            }
            else if(arg=="--rivers") riverOutput=true;
            else if(arg=="--snow") {
                snowSite=planet::snowExperiment(next());
                if(!snowSite) throw std::invalid_argument("Snow must be natural, fine, large, blizzard, drifting or thaw");
            }
            else if(arg=="--phenomenon") {phenomenon=planet::phenomenonType(next());if(!phenomenon) throw std::invalid_argument("Phenomenon must be natural, rainbow, halo, pillar, aurora, lightning, fog or dust");}
            else if(arg=="--no-phenomena") phenomenaEnabled=false;
            else if(arg=="--no-snow") snowEnabled=false;
            else if(arg=="--no-ice") iceEnabled=false;
            else if(arg=="--ice") {iceMode=planet::iceExperiment(next());if(!iceMode) throw std::invalid_argument("Ice must be natural, freeze or thaw");}
            else if(arg=="--ice-hours") {iceHours=number(next());if(iceHours<0 || iceHours>168) throw std::invalid_argument("Ice preview must be 0..168 hours");}
            else if(arg=="--snow-seconds") {
                snowSeconds=number(next());
                if(*snowSeconds<0 || *snowSeconds>3600) throw std::invalid_argument("Snow preview must be 0..3600 seconds");
            }
            else if(arg=="--deer") deer=true;
            else if(arg=="--rocks") {
                stones=planet::stoneVisit(next());
                if(!stones) throw std::invalid_argument("Fieldstone site must be pile, moss or dry");
            }
            else if(arg=="--forest") {
                forestSite=planet::forestType(next());floraOutput=true;
                if(!forestSite) throw std::invalid_argument("Forest must be jungle, temperate, taiga or mixed");
            }
            else if(arg=="--no-fauna") faunaEnabled=false;
            else if(arg=="--fauna-seconds") {
                faunaSeconds=number(next());
                if(*faunaSeconds<0 || *faunaSeconds>3600) throw std::invalid_argument("Fauna preview must be 0..3600 seconds");
            }
            else if(arg=="--no-inland-waters") inlandEnabled=false;
            else if(arg=="--no-rivers") {riversEnabled=false;riverOutput=true;}
            else if(arg=="--river") {riverSite=planet::riverKind(next());riverOutput=true;if(!riverSite) throw std::invalid_argument("River must be stream, small, river, major, great or island");}
            else if (arg == "--day") day = number(next());
            else if (arg == "--map") mapPath = next();
            else if(arg=="--audio") audioPath=next();
            else if(arg=="--no-sound") soundEnabled=false;
            else if(arg=="--volume") {
                volume=number(next())/100;
                if(volume<0 || volume>1) throw std::invalid_argument("Volume must be 0..100 percent");
            }
            else if(arg=="--audio-seconds") {
                audioSeconds=number(next());audioDurationSet=true;
                if(audioSeconds<.1 || audioSeconds>60) throw std::invalid_argument("Audio duration must be 0.1..60 seconds");
            }
            else if (arg == "--coast") coast=true;
            else if(arg=="--no-global-weather") {globalEnabled=false;globalOutput=true;}
            else if(arg=="--storm") {
                storm=planet::stormKind(next());globalOutput=true;
                if(!storm) throw std::invalid_argument("Storm must be cyclone, hurricane or thunderstorm");
            }
            else if(arg=="--global-hours") {
                globalHours=number(next());globalOutput=true;
                if(globalHours<0 || globalHours>240) throw std::invalid_argument("Global preview must be 0..240 hours");
            }
            else if(arg=="--flora") floraOutput=true;
            else if(arg=="--grove") { grove=true;floraOutput=true; }
            else if(arg=="--meadow") { meadow=true;floraOutput=true; }
            else if(arg=="--flora-day") {floraDay=number(next());if(std::abs(*floraDay)>1e7) throw std::invalid_argument("Invalid biological calendar day");floraOutput=true;}
            else if(arg=="--young-flora") { youngFlora=true;floraOutput=true; }
            else if(arg=="--grow-days") {
                growDays=number(next());floraOutput=true;
                if(growDays<0 || growDays>365250) throw std::invalid_argument("Growth days must be 0..365250");
            }
            else if (arg == "--wind-m-s") {
                waterWind=number(next());
                if(*waterWind<0 || *waterWind>40) throw std::invalid_argument("Water wind must be in [0,40] m/s");
            }
            else if (arg == "--weather") {
                weatherSeconds=number(next());
                if(*weatherSeconds<0 || *weatherSeconds>3600) throw std::invalid_argument("Weather duration must be in [0,3600] seconds");
            }
            else if (arg == "--water") {
                waterSeconds=number(next());
                if(*waterSeconds<0 || *waterSeconds>3600) throw std::invalid_argument("Water duration must be in [0,3600] seconds");
            }
            else if (arg == "--rain-mm-h") {
                rainMmH=number(next());
                if(rainMmH<0 || rainMmH>200) throw std::invalid_argument("Rain experiment must be in [0,200] mm/h");
            }
            else if(arg=="--landmark") {
                landmark=planet::landmarkType(next());
                if(!landmark) throw std::invalid_argument("Landmark must be cave, canyon, mountains, valley, gorge, wetland, pond, lake, bay, cliff, spit or grotto");
            }
            else if (arg == "--help") {
                std::cout << "planet_cli [--seed uint64] [--sample latitude longitude] [--day days_since_perihelion] [--map world.ppm] [--weather 0..3600_seconds] [--water 0..3600_seconds] [--rain-mm-h 0..200] [--landmark cave|canyon|mountains|valley|gorge|wetland|pond|lake|bay|cliff|spit|grotto] [--coast] [--wind-m-s 0..40] [--flora] [--grove] [--young-flora] [--grow-days 0..365250]\n";
                std::cout << "Global weather: [--storm cyclone|hurricane|thunderstorm] [--global-hours 0..240] [--no-global-weather]\n";
                std::cout << "Global water: [--rivers] [--river stream|small|river|major|great|island] [--no-rivers] [--no-inland-waters]\n";
                std::cout << "Lighting: [--lighting] [--sky-scene day|dusk|moonlit|moonless]\n";
                std::cout << "Geology: [--geology] [--rock-depth 0..80000_metres] [--geology --map plates.ppm]\n";
                std::cout << "Flowering: [--meadow] [--flora-day days_since_perihelion]\n";
                std::cout << "Forests: [--forest jungle|temperate|taiga|mixed]; highlands: --landmark mountains|valley; fieldstones: --rocks pile|moss|dry\n";
                std::cout << "Atmosphere: [--phenomenon natural|rainbow|halo|pillar|aurora|lightning|fog|dust] [--no-phenomena]\n";
                std::cout << "Ice: [--ice natural|freeze|thaw] [--ice-hours 0..168] [--no-ice]\n";
                std::cout << "Snow: [--snow natural|fine|large|blizzard|drifting|thaw] [--snow-seconds 0..3600] [--no-snow]\n";
                std::cout << "Animals: [--deer] [--fauna-seconds 0..3600] [--no-fauna]\n";
                std::cout << "Procedural audio: [--audio output.wav] [--audio-seconds 0.1..60] [--volume 0..100] [--no-sound]\n";
                return 0;
            } else throw std::invalid_argument("Unknown option: " + arg);
        }
        if (std::abs(lat)>90 || std::abs(lon)>180 || std::abs(day)>1e7) throw std::invalid_argument("Coordinates or time outside supported range");
        if(weatherSeconds && waterSeconds && *weatherSeconds!=*waterSeconds)
            throw std::invalid_argument("Weather and water share one duration; supply the same seconds");
        if(rainMmH>0 && !waterSeconds) throw std::invalid_argument("--rain-mm-h requires --water duration");
        if(audioDurationSet && audioPath.empty()) throw std::invalid_argument("--audio-seconds requires --audio output.wav");
        if(faunaSeconds && !deer) throw std::invalid_argument("--fauna-seconds requires --deer");
        if(iceHours>0 && !iceMode) throw std::invalid_argument("--ice-hours requires --ice");
        if(iceMode && !iceEnabled) throw std::invalid_argument("--ice requires Ice enabled");
        if(snowSeconds && !snowSite) throw std::invalid_argument("--snow-seconds requires --snow");
        const double duration=waterSeconds.value_or(weatherSeconds.value_or(0))+snowSeconds.value_or(0);
        planet::World world(config);world.modules().set(planet::Module::Phenomena,phenomenaEnabled);world.modules().set(planet::Module::GlobalWeather,globalEnabled);
        world.modules().set(planet::Module::Sound,soundEnabled);world.modules().set(planet::Module::Ice,iceEnabled);
        world.modules().set(planet::Module::Fauna,faunaEnabled);world.modules().set(planet::Module::Snow,snowEnabled);
        world.modules().set(planet::Module::Rivers,riversEnabled);world.modules().set(planet::Module::InlandWaters,inlandEnabled);
        if(floraOutput && !sample && !coast && !landmark) {
            const auto p=world.findLand();lat=planet::degrees(planet::latitude(p));lon=planet::degrees(planet::longitude(p));sample=true;
        }
        if(landmark) {
            const auto place=world.findLandmark(*landmark,world.findLand());
            lat=planet::degrees(planet::latitude(place.position)); lon=planet::degrees(planet::longitude(place.position)); sample=true;
        }
        if(coast) {
            const auto p=world.findCoast().lookToward;
            lat=planet::degrees(planet::latitude(p)); lon=planet::degrees(planet::longitude(p)); sample=true;
        }
        if(grove && !coast) {
            const auto p=planet::findGrove(world).position;
            lat=planet::degrees(planet::latitude(p));lon=planet::degrees(planet::longitude(p));sample=true;
        }
        if(forestSite) {
            const auto p=planet::findForest(world,*forestSite,day*86400).position;
            lat=planet::degrees(planet::latitude(p));lon=planet::degrees(planet::longitude(p));sample=true;
        }
        std::optional<planet::StoneObservation> fieldstone;
        if(stones) {
            fieldstone=planet::findFieldstone(world,*stones);
            lat=planet::degrees(planet::latitude(fieldstone->position));lon=planet::degrees(planet::longitude(fieldstone->position));sample=true;
        }
        if(meadow) {
            const auto p=planet::findMeadow(world).position;
            lat=planet::degrees(planet::latitude(p));lon=planet::degrees(planet::longitude(p));sample=true;
        }
        if(riverSite) {
            if(!riversEnabled) throw std::invalid_argument("--river requires enabled rivers");
            const auto place=world.waterNetwork()->find(*riverSite,world.findLand());
            const auto p=*riverSite==planet::RiverKind::Island ? place.island : place.center;
            lat=planet::degrees(planet::latitude(p));lon=planet::degrees(planet::longitude(p));sample=true;
        }
        if(phenomenon && *phenomenon!=planet::Phenomenon::Natural) {
            const auto site=planet::findPhenomenon(world,*phenomenon,day*86400);
            lat=planet::degrees(planet::latitude(site.position));lon=planet::degrees(planet::longitude(site.position));day=site.seconds/86400;sample=true;
        }
        if(iceMode && !sample && !coast && !riverSite) {
            const auto p=world.landscape()->patch(world.findLandmark(planet::Landform::Pond,world.findLand()).position)->anchor;
            lat=planet::degrees(planet::latitude(p));lon=planet::degrees(planet::longitude(p));sample=true;
        }
        auto location=planet::direction(planet::radians(lat),planet::radians(lon));
        if(snowSite) {
            location=planet::findSnowfield(world,sample ? location : world.findLand(),day*86400);
            lat=planet::degrees(planet::latitude(location));lon=planet::degrees(planet::longitude(location));sample=true;
        }
        planet::Fauna fauna;
        if(deer) {
            const auto site=planet::findDeerHabitat(world,sample ? location : world.findLand());
            if(!fauna.focus(world,site)) throw std::runtime_error("Deer habitat has insufficient clear ground for the herd");
            location=planet::normalized(site.home+site.outward*(110/config.radius));
            lat=planet::degrees(planet::latitude(location));lon=planet::degrees(planet::longitude(location));sample=true;
            fauna.advance(world,location,faunaSeconds.value_or(0),world.surface(location)+1.75,true,false);
        }
        if(skyScene) day=planet::skySceneTime(config,location,day*86400,*skyScene)/86400;
        std::optional<planet::Simulation> model;
        double previewSeconds=0;
        if(iceMode || phenomenon || !phenomenaEnabled || weatherSeconds || waterSeconds || waterWind || coast || globalOutput || snowSite || !audioPath.empty()) {
            model.emplace(world,location,day*86400,waterWind,globalHours);previewSeconds=model->global.elapsed();
            if(storm) {
                if(!model->global.strongest(*storm)) throw std::runtime_error("No active storm of the requested kind on this planet");
                location=model->global.observation(*storm);lat=planet::degrees(planet::latitude(location));lon=planet::degrees(planet::longitude(location));
                model->advance(world,location,0);
            }
            if(iceMode) model->water.setIceExperiment(*iceMode);
            if(snowSite) model->water.snow.setExperiment(*snowSite);
            model->setRainExperiment(rainMmH);
            for(double remaining=duration;remaining>1e-9;) {
                const double step=std::min(60.0,remaining);model->advance(world,location,step);remaining-=step;
            }
        }
        if(model && iceHours>0) model->water.previewIce(world,model->weather,iceHours*3600);
        std::uint64_t audioFrames=0,thunderEvents=0;unsigned audioPeak=0;
        if(!audioPath.empty()) {
            planet::Explorer listener(world);listener.teleport(world,location,&model->water);
            planet::SoundSceneSampler sampler;
            planet::SoundSynth synth(config.seed);audioFrames=static_cast<std::uint64_t>(std::llround(audioSeconds*planet::SoundSynth::sampleRate));
            std::vector<std::int16_t> pcm(static_cast<std::size_t>(audioFrames*2));
            for(std::size_t offset=0;offset<pcm.size();) {
                const auto count=std::min<std::size_t>(2048,pcm.size()-offset);
                synth.setScene(sampler.sample(world,*model,listener,volume));synth.render(std::span(pcm).subspan(offset,count));
                model->advance(world,location,static_cast<double>(count)/(2*planet::SoundSynth::sampleRate));offset+=count;
            }
            for(const auto value:pcm) audioPeak=std::max(audioPeak,static_cast<unsigned>(std::abs(static_cast<int>(value))));
            thunderEvents=synth.thunderCount();planet::writeWave(audioPath,pcm);
        }
        const double totalDuration=duration+static_cast<double>(audioFrames)/planet::SoundSynth::sampleRate;
        const double finalTime=day*86400+previewSeconds+totalDuration;
        if (sample || mapPath.empty() || model) {
            const auto s = world.sample(location,finalTime);
            std::cout << std::fixed << std::setprecision(6)
                      << "{\n  \"seed\": " << config.seed
                      << ",\n  \"latitude_deg\": " << lat << ",\n  \"longitude_deg\": " << lon
                      << ",\n  \"elevation_m\": " << s.elevation
                      << ",\n  \"temperature_K\": " << s.temperature
                      << ",\n  \"pressure_Pa\": " << s.pressure
                      << ",\n  \"density_kg_m3\": " << s.density
                      << ",\n  \"annual_precipitation_mm\": " << s.precipitation
                      << ",\n  \"insolation_W_m2\": " << s.insolation
                      << ",\n  \"landform\": \"" << planet::landformName(s.landform) << '"'
                      << ",\n  \"water_level_m\": " << s.waterLevel
                      << ",\n  \"water_depth_m\": " << s.waterDepth
                      << ",\n  \"wetness\": " << s.wetness
                      << ",\n  \"biome\": \"" << planet::biomeName(s.biome) << '"';
            if(fieldstone) {
                const auto& target=fieldstone->target;
                std::cout << ",\n  \"fieldstone\": {\"rock\": \"" << planet::rockName(target.lithology) << "\", \"members\": " << fieldstone->members
                          << ", \"radius_m\": " << target.radius << ", \"exposed_height_m\": " << target.height
                          << ", \"moss_potential\": " << target.moss << "}";
            }
            if(lightingOutput) {
                planet::SkyConditions sky;sky.altitude=s.elevation;
                if(model && model->weather.cloudsEnabled()) {
                    const auto air=model->weather.sample(location);
                    sky.cloudWater=sky.sunCloudWater=air.cloudWater;sky.rainMmH=air.rainRate*3600;
                }
                const auto light=planet::lighting(config,location,finalTime,sky);
                std::cout << ",\n  \"lighting\": {\"sun_elevation_deg\": " << planet::degrees(light.elevation)
                          << ", \"sun_lux\": " << light.sunLux << ", \"sky_lux\": " << light.skyLux
                          << ", \"moon_elevation_deg\": " << planet::degrees(light.moon.elevation) << ", \"moon_illuminated\": " << light.moon.illuminated
                          << ", \"moon_lux\": " << light.moonLux << ", \"star_visibility\": " << light.starVisibility << "}";
            }
            if(geologyOutput) {
                const auto c=world.geology(location,s.elevation);const auto& t=c.tectonics;
                std::cout << ",\n  \"geology\": {\"plate_id\": " << t.plate << ", \"neighbor_id\": " << t.neighbor
                          << ", \"boundary\": \"" << planet::boundaryName(t.boundary) << "\", \"boundary_distance_km\": " << t.boundaryDistance/1000
                          << ", \"east_cm_per_year\": " << planet::dot(t.velocity,planet::east(location))
                          << ", \"north_cm_per_year\": " << planet::dot(t.velocity,planet::north(location))
                          << ", \"boundary_closing_cm_per_year\": " << t.closing << ", \"boundary_shear_cm_per_year\": " << t.shear
                          << ", \"crust\": \"" << planet::crustName(t.crust) << "\", \"crust_thickness_km\": " << t.thickness/1000
                          << ", \"moho_elevation_m\": " << c.moho() << ", \"sedimentary_cover_m\": " << c.sedimentThickness()
                          << ", \"surface_rock\": \"" << planet::rockName(c.rockAt(c.surface).rock)
                          << "\", \"depth_m\": " << rockDepth << ", \"rock\": \"" << planet::rockName(c.rockAt(c.surface-rockDepth).rock) << "\"}";
            }
            if(iceMode || phenomenon || !phenomenaEnabled) {
                const double altitude=world.surface(location)+1.75;
                const auto forcing=planet::phenomenaForcing(world,*model,location,altitude,finalTime,phenomenon.value_or(planet::Phenomenon::Natural),totalDuration);
                const auto state=planet::atmosphericPhenomena(config,location,finalTime,forcing);
                double flashes=0;for(const auto& flash:state.flashes) flashes+=flash.intensity;
                std::cout << ",\n  \"phenomena\": {\"enabled\": " << (state.enabled ? "true" : "false")
                    << ", \"experiment\": \"" << planet::phenomenonName(phenomenon.value_or(planet::Phenomenon::Natural)) << '"'
                    << ", \"rainbow\": " << state.rainbow << ", \"halo\": " << state.halo << ", \"pillar\": " << state.pillar
                    << ", \"aurora\": " << state.aurora << ", \"distant_lightning\": " << flashes << ", \"fog\": " << state.fog << ", \"dust\": " << state.dust
                    << ", \"visibility_m\": " << state.visibility << ", \"dew_point_K\": " << state.dewPointK
                    << ", \"magnetic_latitude_deg\": " << planet::degrees(state.magneticLatitude)
                    << ", \"optical_triangles\": " << planet::atmosphericSky(config,location,altitude,finalTime,finalTime,state).size()/3
                    << ", \"dust_particles\": " << planet::dustParticles(config,location,altitude-1.75,finalTime,forcing.velocity,state.dust).size() << '}';
            }
            if(snowSite || !snowEnabled) {
                const auto pack=model ? model->water.snow.sample(location) : planet::SnowSample{};
                const auto b=model ? model->water.snow.budget() : planet::SnowBudget{};
                const auto a=model ? model->water.snow.atmosphere(world,model->weather,location,world.surface(location)) : planet::SnowAtmosphere{};
                std::cout << ",\n  \"snow\": {\"enabled\": " << (snowEnabled ? "true" : "false")
                    << ", \"experiment\": \"" << planet::snowExperimentName(snowSite.value_or(planet::SnowExperiment::Natural))
                    << "\", \"elapsed_s\": " << (model ? model->water.snow.seconds() : 0)
                    << ", \"depth_m\": " << pack.depth << ", \"swe_mm\": " << pack.swe*1000
                    << ", \"falling_mm_h\": " << a.fallingMmH << ", \"large_fraction\": " << a.large
                    << ", \"visibility_m\": " << a.visibility << ", \"blowing\": " << a.blowing
                    << ", \"stored_m3\": " << b.storedM3 << ", \"snowfall_m3\": " << b.snowfallM3
                    << ", \"melt_m3\": " << b.meltM3 << ", \"sublimated_m3\": " << b.sublimatedM3
                    << ", \"export_m3\": " << b.exportM3 << ", \"transported_m3\": " << b.redistributedM3
                    << ", \"residual_m3\": " << b.residual() << '}';
            }
            if(deer || !faunaEnabled) {
                const auto animals=fauna.visible(location);
                std::cout << ",\n  \"fauna\": {\"enabled\": " << (faunaEnabled ? "true" : "false")
                    << ", \"elapsed_s\": " << fauna.elapsed() << ", \"steps\": " << fauna.steps() << ", \"deer\": [";
                for(std::size_t i=0;i<animals.size();++i) {
                    const auto& a=animals[i];if(i) std::cout << ',';
                    std::cout << "{\"id\": \"" << a.id << "\", \"herd_id\": \"" << a.herd << "\", \"activity\": \"" << planet::deerActivityName(a.activity)
                        << "\", \"latitude_deg\": " << planet::degrees(planet::latitude(a.up)) << ", \"longitude_deg\": " << planet::degrees(planet::longitude(a.up))
                        << ", \"speed_m_s\": " << a.speed << ", \"male\": " << (a.male ? "true" : "false") << '}';
                }
                std::cout << "]}";
            }
            if(iceMode && model) {
                const auto ice=planet::liquidAt(world,&model->water,&model->motion,location).ice;const auto b=model->water.iceBudget();
                std::cout << ",\n  \"ice\": {\"experiment\": \"" << planet::iceExperimentName(*iceMode) << "\", \"thermal_preview_hours\": " << iceHours
                    << ", \"thickness_m\": " << ice.thickness << ", \"coverage\": " << ice.cover << ", \"supports\": " << (ice.supports ? "true" : "false")
                    << ", \"stored_m3\": " << b.storedM3 << ", \"frozen_m3\": " << b.frozenM3 << ", \"melted_m3\": " << b.meltedM3 << ", \"residual_m3\": " << b.residual() << '}';
            }
            if(riverOutput) {
                const auto atlas=world.waterNetwork();const auto river=riversEnabled ? atlas->sample(location) : planet::RiverSample{};
                const auto current=atlas->oceanCurrent(location);
                std::cout << ",\n  \"rivers\": {\"enabled\": " << (riversEnabled ? "true" : "false")
                    << ", \"wet\": " << (river.wet ? "true" : "false") << ", \"reaches\": " << atlas->reaches().size()
                    << ", \"runoff_m3_s\": " << atlas->runoff() << ", \"outlet_discharge_m3_s\": " << atlas->oceanDischarge()
                    << ", \"island\": " << (river.island ? "true" : "false") << ", \"bank_grade\": " << river.bankGrade
                    << ", \"width_m\": " << river.width << ", \"depth_m\": " << river.depth << ", \"level_m\": " << river.level
                    << ", \"discharge_m3_s\": " << river.discharge << ", \"speed_m_s\": " << river.speed
                    << ", \"flow_east_m_s\": " << planet::dot(river.current,planet::east(location))
                    << ", \"flow_north_m_s\": " << planet::dot(river.current,planet::north(location))
                    << ", \"ocean_current_m_s\": " << planet::length(current) << ", \"circulation_residual\": " << atlas->circulationResidual() << '}';
            }
            if(!audioPath.empty()) std::cout << ",\n  \"audio\": {\"sample_rate_hz\": " << planet::SoundSynth::sampleRate
                << ", \"channels\": 2, \"frames\": " << audioFrames << ", \"peak_pcm\": " << audioPeak
                << ", \"thunder_events\": " << thunderEvents << ", \"volume\": " << volume << '}';
            if(floraOutput) {
                planet::Flora flora;flora.setYoung(youngFlora);flora.setCalendarDay(floraDay.value_or(day));flora.advanceDays(world,std::min(365250.0,growDays+totalDuration/86400));
                auto plants=planet::surfaceObjects(world,location,80,true,&flora);
                std::erase_if(plants,[](const auto& o) { return o.species==planet::Species::None; });
                std::sort(plants.begin(),plants.end(),[&](const auto& a,const auto& b) { return planet::length(a.up-location)<planet::length(b.up-location); });
                std::array<unsigned,planet::speciesCount> counts{};
                double heightSum=0,maximumHeight=0;unsigned marine=0,freshwater=0,blooming=0,budding=0,seeding=0,trees=0,lianaHosts=0;
                for(const auto& p:plants) { ++counts[static_cast<unsigned>(p.species)];heightSum+=p.height;if(planet::plantTraits(p.species).aquatic) {if(planet::freshwaterPlant(p.species)) ++freshwater;else ++marine;}
                    maximumHeight=std::max(maximumHeight,p.height);if(p.kind==planet::DetailKind::Tree) ++trees;if(p.lianas()) ++lianaHosts;
                    if(p.flowers.bloom>.02) ++blooming;
                    if(p.flowers.buds>.02) ++budding;
                    if(p.flowers.seeds>.02) ++seeding;
                }
                std::cout << ",\n  \"flora\": {\n    \"elapsed_days\": " << flora.days() << ",\n    \"plants\": " << plants.size()
                    << ",\n    \"marine_plants\": " << marine << ",\n    \"freshwater_plants\": " << freshwater << ",\n    \"height_sum_m\": " << heightSum
                    << ",\n    \"maximum_height_m\": " << maximumHeight << ",\n    \"trees\": " << trees << ",\n    \"liana_hosts\": " << lianaHosts
                    << ",\n    \"calendar_day\": " << flora.calendarDay() << ",\n    \"flowering_plants\": " << blooming
                    << ",\n    \"budding_plants\": " << budding << ",\n    \"seed_head_plants\": " << seeding << ",\n    \"species\": [";
                bool comma=false;
                for(unsigned i=1;i<counts.size();++i) if(counts[i]) {
                    if(comma) std::cout << ',';
                    std::cout << "{\"name\": \"" << planet::plantTraits(static_cast<planet::Species>(i)).name << "\", \"count\": " << counts[i] << '}';comma=true;
                }
                std::cout << "],\n    \"nearest\": [";
                for(std::size_t i=0;i<std::min<std::size_t>(plants.size(),8);++i) {
                    const auto& p=plants[i];if(i) std::cout << ',';
                    std::cout << "{\"site_id\": \"" << p.id << "\", \"species\": \"" << planet::plantTraits(p.species).name
                        << "\", \"stage\": \"" << planet::stageName(p.plant.stage) << "\", \"age_days\": " << p.plant.ageDays
                        << ", \"height_m\": " << p.height << ", \"generation\": " << p.plant.generation
                        << ", \"flower_phase\": \"" << planet::flowerPhaseName(p.flowers.phase) << "\", \"bloom\": " << p.flowers.bloom
                        << ", \"buds\": " << p.flowers.buds << ", \"seed_heads\": " << p.flowers.seeds << '}';
                }
                std::cout << "]\n  }";
            }
            if(model) {
                const auto& simulation=*model;const auto& global=simulation.global;
                const auto synoptic=global.sample(location);const auto globalWater=global.budget();
                std::cout << ",\n  \"global_weather\": {\n    \"enabled\": " << (global.enabled() ? "true" : "false")
                    << ",\n    \"elapsed_s\": " << global.elapsed() << ",\n    \"steps\": " << global.steps()
                    << ",\n    \"sea_level_pressure_Pa\": " << synoptic.pressure << ",\n    \"wind_10m_m_s\": " << planet::length(synoptic.velocity)
                    << ",\n    \"severity\": " << synoptic.severity << ",\n    \"convection\": " << synoptic.convection
                    << ",\n    \"stored_water_kg\": " << globalWater.storedKg << ",\n    \"budget_error_kg\": " << globalWater.residualKg()
                    << ",\n    \"systems\": [";
                for(std::size_t i=0;i<global.storms().size();++i) {
                    const auto& system=global.storms()[i];if(i) std::cout << ',';
                    std::cout << "{\"id\": \"" << system.id << "\", \"kind\": \"" << planet::stormName(system.kind)
                        << "\", \"latitude_deg\": " << planet::degrees(planet::latitude(system.center))
                        << ", \"longitude_deg\": " << planet::degrees(planet::longitude(system.center))
                        << ", \"age_h\": " << system.age/3600 << ", \"pressure_amplitude_Pa\": " << system.deficit << '}';
                }
                std::cout << "]\n  }";
                const auto& weather=simulation.weather;
                const auto liquid=planet::liquidAt(world,&simulation.water,&simulation.motion,location);
                std::cout << ",\n  \"water_motion\": {\n    \"wind_10m_m_s\": " << planet::length(simulation.motion.forcingWind())
                          << ",\n    \"significant_wave_height_m\": " << simulation.motion.significantHeight()
                          << ",\n    \"mean_wave_period_s\": " << simulation.motion.meanWavePeriod()
                          << ",\n    \"surface_elevation_m\": " << liquid.level << ",\n    \"water_depth_m\": " << liquid.depth
                          << ",\n    \"current_east_m_s\": " << planet::dot(liquid.current,planet::east(location))
                          << ",\n    \"current_north_m_s\": " << planet::dot(liquid.current,planet::north(location)) << "\n  }";
                const auto air=weather.sample(location); const auto water=weather.budget();
                std::cout << ",\n  \"weather\": {\n    \"elapsed_s\": " << totalDuration
                          << ",\n    \"layer_altitude_m\": " << weather.layerAltitude()
                          << ",\n    \"wind_east_m_s\": " << air.wind.east << ",\n    \"wind_north_m_s\": " << air.wind.north
                          << ",\n    \"relative_humidity\": " << air.humidity << ",\n    \"cloud_water_kg_m2\": " << air.cloudWater
                          << ",\n    \"rain_mm_h\": " << air.rainRate*3600
                          << ",\n    \"stored_water_kg\": " << water.storedKg << ",\n    \"evaporated_kg\": " << water.evaporatedKg
                          << ",\n    \"domain_exchange_kg\": " << water.domainExchangeKg << ",\n    \"synoptic_exchange_kg\": " << water.synopticExchangeKg
                          << ",\n    \"precipitated_kg\": " << water.precipitatedKg << ",\n    \"budget_error_kg\": " << water.residualKg() << "\n  }";
                if(waterSeconds) {
                    const auto ground=simulation.water.sample(location); const auto runoff=simulation.water.budget();
                    double maximumDepth=0,maximumChange=0;
                    for(const auto& c:simulation.water.grid().cells) if(!c.sea && !c.masked) {
                        maximumDepth=std::max(maximumDepth,c.water);
                        maximumChange=std::max(maximumChange,std::abs(c.soil-c.initialSoil));
                    }
                    std::cout << ",\n  \"surface_water\": {\n    \"elapsed_s\": " << totalDuration
                        << ",\n    \"experiment_rain_mm_h\": " << rainMmH
                        << ",\n    \"depth_m\": " << ground.depth << ",\n    \"maximum_depth_m\": " << maximumDepth
                        << ",\n    \"flow_east_m_s\": " << ground.velocity.east << ",\n    \"flow_north_m_s\": " << ground.velocity.north
                        << ",\n    \"soil_saturation\": " << ground.saturation << ",\n    \"bed_change_m\": " << ground.bedChange
                        << ",\n    \"maximum_bed_change_m\": " << maximumChange << ",\n    \"stored_water_m3\": " << runoff.storedWaterM3
                        << ",\n    \"rain_m3\": " << runoff.rainM3 << ",\n    \"melt_m3\": " << runoff.meltM3
                        << ",\n    \"evaporated_m3\": " << runoff.evaporatedM3
                        << ",\n    \"drained_m3\": " << runoff.drainedM3 << ",\n    \"boundary_water_m3\": " << runoff.boundaryM3
                        << ",\n    \"water_error_m3\": " << runoff.waterResidual() << ",\n    \"solid_error_kg\": " << runoff.solidResidual()
                        << ",\n    \"eroded_kg\": " << runoff.erodedKg << ",\n    \"deposited_kg\": " << runoff.depositedKg << "\n  }";
                }
            }
            std::cout << "\n}\n";
        }
        if (!mapPath.empty()) {
            constexpr int width = 1024, height = 512;
            std::ofstream file(mapPath,std::ios::binary);
            if (!file) throw std::runtime_error("Cannot open output map");
            file << "P6\n" << width << ' ' << height << "\n255\n";
            for (int y=0; y<height; ++y) for (int x=0; x<width; ++x) {
                const auto p = planet::direction(planet::pi/2-(y+0.5)*planet::pi/height,(x+0.5)*planet::tau/width-planet::pi);
                planet::Color color;
                if(geologyOutput) color=planet::tectonicMapColor(world.tectonics(p));
                else {
                    const auto s=world.sample(p,finalTime);color=world.color(s);
                    if(s.ocean) {
                        const double depth=planet::clamp(-s.elevation/5000,0.0,1.0);
                        color={0.03f,static_cast<float>(0.32-0.19*depth),static_cast<float>(0.43-0.19*depth)};
                    }
                }
                const unsigned char rgb[]{static_cast<unsigned char>(planet::clamp(color.r,0.0f,1.0f)*255),
                                          static_cast<unsigned char>(planet::clamp(color.g,0.0f,1.0f)*255),
                                          static_cast<unsigned char>(planet::clamp(color.b,0.0f,1.0f)*255)};
                file.write(reinterpret_cast<const char*>(rgb),3);
            }
            if (!file) throw std::runtime_error("Map write failed");
            std::cerr << "Wrote 1024 x 512 " << (geologyOutput ? "tectonic" : "biome") << " map: " << mapPath << '\n';
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "planet_cli: " << error.what() << '\n';
        return 1;
    }
}
