#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>

namespace planet {
// Left Alt is both a movement key and the prefix of Alt+Z. Keep a short tap
// until key-up so an intervening simulation frame cannot move the explorer.
class DescentKey {
public:
    void press(std::uint32_t time) {
        if(pressed_) return;
        pressed_=time;shortcut_=false;sustained_=false;
    }
    void useForShortcut() {shortcut_=true;}
    void release(std::uint32_t time) {
        if(pressed_ && !shortcut_ && !sustained_)
            tapSeconds_+=.001*std::clamp(elapsed(time),0,chordMilliseconds);
        pressed_.reset();
    }
    double fraction(std::uint32_t now,double stepSeconds) {
        if(stepSeconds<=0) return 0;
        const double tap=std::min(tapSeconds_,stepSeconds);
        tapSeconds_-=tap;
        if(pressed_ && !shortcut_ && elapsed(now)>=chordMilliseconds) {
            sustained_=true;
            return 1;
        }
        return tap/stepSeconds;
    }
private:
    static constexpr int chordMilliseconds=120;
    int elapsed(std::uint32_t time) const {return static_cast<std::int32_t>(time-*pressed_);}
    std::optional<std::uint32_t> pressed_;
    double tapSeconds_=0;
    bool shortcut_=false,sustained_=false;
};
}
