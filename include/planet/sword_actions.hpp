#pragma once
#include <cstdint>
#include <optional>

namespace planet {
// Animation weights in the explorer's local pose. A delayed follow-through
// gives the sweep a different return path even when the camera is stationary.
struct SwordMotion {
    double windup=0,slash=0,follow=0,thrust=0,block=0;
};

class SwordActions {
public:
    static constexpr std::uint32_t holdMilliseconds=250;
    void press(std::uint32_t timestamp);
    void release(std::uint32_t timestamp);
    void block(bool down);
    void cancel();
    SwordMotion update(std::uint32_t now,double seconds);
private:
    enum class Action { Rest, Slash, Thrust, Block };
    void begin(Action action);
    std::optional<std::uint32_t> pressed_;
    bool blocking_=false;
    Action current_=Action::Rest,queued_=Action::Rest;
    double elapsed_=0;
    SwordMotion start_,motion_;
};
}
