#include "planet/preferences.hpp"
#include "planet/file_io.hpp"
#include <charconv>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace planet {
namespace {
constexpr std::array<std::string_view,moduleCount> keys{"terrain","ocean","atmosphere","climate","biomes","detail","wind","clouds","water","erosion","landforms","caves","water_motion","plant_growth","global_weather","sound","rivers","inland_waters","fauna","snow","phenomena","ice"};
std::string_view trim(std::string_view text) {
    const auto first=text.find_first_not_of(" \t\r\n");
    if(first==text.npos) return {};
    return text.substr(first,text.find_last_not_of(" \t\r\n")-first+1);
}
}
std::optional<std::uint64_t> parseSeed(std::string_view text) {
    if(text.empty() || text.find_first_not_of("0123456789")!=text.npos) return std::nullopt;
    std::uint64_t value=0;const auto result=std::from_chars(text.data(),text.data()+text.size(),value);
    if(result.ec!=std::errc{} || result.ptr!=text.data()+text.size()) return std::nullopt;
    return value;
}
Preferences parsePreferences(std::string_view text) {
    if(text.size()>16384) throw std::invalid_argument("Settings file is too large");
    Preferences preferences;bool version=false;
    while(!text.empty()) {
        const auto newline=text.find('\n');const auto line=trim(text.substr(0,newline));
        text=newline==text.npos ? std::string_view{} : text.substr(newline+1);
        if(line.empty() || line.front()=='#' || line.front()==';') continue;
        const auto equals=line.find('=');
        if(equals==line.npos) throw std::invalid_argument("Invalid settings line");
        const auto key=trim(line.substr(0,equals)),value=trim(line.substr(equals+1));
        if(key=="version") { if(value!="1") throw std::invalid_argument("Unsupported settings version");version=true; }
        else if(key=="seed") {
            const auto seed=parseSeed(value);if(!seed) throw std::invalid_argument("Invalid saved seed");preferences.seed=*seed;
        } else if(key=="volume") {
            const auto volume=parseSeed(value);if(!volume || *volume>100) throw std::invalid_argument("Invalid saved volume");
            preferences.volume=static_cast<unsigned>(*volume);
        } else if(key=="gamma" || key=="brightness") {
            const auto number=parseSeed(value);
            if(!number || *number<50 || *number>(key=="gamma" ? 250 : 150)) throw std::invalid_argument("Invalid display correction");
            (key=="gamma" ? preferences.gamma : preferences.brightness)=static_cast<unsigned>(*number);
        } else {
            const auto module=std::find(keys.begin(),keys.end(),key);
            if(key!="grid" && key!="interface" && key!="sky" && key!="shadows" &&
               key!="crosshair" && key!="surface_info" && module==keys.end()) continue;
            if(value!="0" && value!="1") throw std::invalid_argument("Invalid settings switch");
            const bool enabled=value=="1";
            if(key=="grid") preferences.grid=enabled;
            else if(key=="interface") preferences.interfaceVisible=enabled;
            else if(key=="crosshair") preferences.crosshair=enabled;
            else if(key=="surface_info") preferences.surfaceInfo=enabled;
            else if(key=="sky") preferences.sky=enabled;
            else if(key=="shadows") preferences.shadows=enabled;
            else preferences.modules.set(static_cast<Module>(module-keys.begin()),enabled);
        }
    }
    if(!version) throw std::invalid_argument("Settings version is missing");
    return preferences;
}
std::string serializePreferences(const Preferences& p) {
    if(p.volume>100) throw std::invalid_argument("Volume must be 0..100");
    (void)displayIntensity(.5,p.gamma,p.brightness);
    std::ostringstream out;out << "version=1\nseed=" << p.seed << "\ngrid=" << p.grid
        << "\ngamma=" << p.gamma << "\nbrightness=" << p.brightness
        << "\ncrosshair=" << p.crosshair << "\nsurface_info=" << p.surfaceInfo
        << "\ninterface=" << p.interfaceVisible << "\nvolume=" << p.volume << "\nsky=" << p.sky << "\nshadows=" << p.shadows << '\n';
    for(unsigned i=0;i<moduleCount;++i) out << keys[i] << '=' << p.modules.requested(static_cast<Module>(i)) << '\n';
    return out.str();
}
PreferencesRead loadPreferences(const std::filesystem::path& path) {
    try {
        if(!std::filesystem::exists(path)) return {};
        if(!std::filesystem::is_regular_file(path) || std::filesystem::file_size(path)>16384)
            throw std::runtime_error("Settings must be a regular file of at most 16 KiB");
        std::ifstream in(path,std::ios::binary);if(!in) throw std::runtime_error("Cannot open settings");
        std::array<char,16385> buffer{};in.read(buffer.data(),static_cast<std::streamsize>(buffer.size()));
        if(in.bad()) throw std::runtime_error("Cannot read settings");
        return {parsePreferences(std::string_view(buffer.data(),static_cast<std::size_t>(in.gcount()))),{}};
    } catch(const std::exception& e) {return {{},e.what()};}
}
void savePreferences(const std::filesystem::path& path,const Preferences& preferences) {
    const auto text=serializePreferences(preferences);
    atomicWriteFile(path,std::as_bytes(std::span(text.data(),text.size())));
}
WindowLayout defaultWindowLayout(int left,int top,int width,int height) {
    if(width<1 || height<1 || width>100000 || height>100000 || std::abs(static_cast<long long>(left))>1000000 || std::abs(static_cast<long long>(top))>1000000) throw std::invalid_argument("Invalid monitor work area");
    const int w=std::max(1,width*4/5),h=std::max(1,height*4/5);
    return {left+(width-w)/2,top+(height-h)/2,w,h};
}
double displayIntensity(double value,unsigned gamma,unsigned brightness) {
    if(!std::isfinite(value) || gamma<50 || gamma>250 || brightness<50 || brightness>150) throw std::invalid_argument("Invalid display correction");
    return std::pow(clamp(value*brightness/100.,0.,1.),100./gamma);
}
} // namespace planet
