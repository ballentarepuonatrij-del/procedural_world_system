#include "planet/sword_actions.hpp"
#include "planet/math.hpp"

namespace planet {
void SwordActions::begin(Action action) {
    current_=action;
    elapsed_=0;
    start_=motion_;
}

void SwordActions::press(std::uint32_t timestamp) {
    if(!blocking_ && !pressed_) pressed_=timestamp;
}

void SwordActions::release(std::uint32_t timestamp) {
    if(!pressed_) return;
    // Button messages can both arrive between two rendered frames. Classify
    // the gesture from their original times, including across tick wrap.
    queued_=timestamp-*pressed_>=holdMilliseconds ? Action::Thrust : Action::Slash;
    pressed_.reset();
}

void SwordActions::block(bool down) {
    if(down && !blocking_) {
        pressed_.reset();
        queued_=Action::Rest;
        begin(Action::Block);
    }
    blocking_=down;
}

void SwordActions::cancel() {
    if(pressed_ || current_!=Action::Rest) begin(Action::Rest);
    pressed_.reset();
    blocking_=false;
    queued_=Action::Rest;
}

SwordMotion SwordActions::update(std::uint32_t now,double seconds) {
    const auto held=pressed_ ? static_cast<std::int32_t>(now-*pressed_) : 0;
    if(held>=static_cast<std::int32_t>(holdMilliseconds)) release(now);
    // A tap of the secondary button still shows a short block. Holding it
    // keeps the pose active. Keep at most one follow-up during recovery.
    if((current_==Action::Block && !blocking_ && elapsed_>=.16) ||
       (current_==Action::Slash && elapsed_>=.49) ||
       (current_==Action::Thrust && elapsed_>=.56)) begin(Action::Rest);
    if(current_==Action::Rest && queued_!=Action::Rest) {
        begin(queued_);
        queued_=Action::Rest;
    }
    elapsed_+=seconds;
    const auto ease=[&](double a,double b){return smoothstep(a,b,elapsed_);};
    SwordMotion target;
    double transition=.14;
    switch(current_) {
    case Action::Rest:
        if(pressed_) target.windup=smoothstep(0,holdMilliseconds,held);
        break;
    case Action::Slash:
        transition=.065;
        target.windup=.58*(1-ease(.06,.17));
        target.slash=ease(.055,.218)*(1-ease(.23,.46));
        target.follow=ease(.14,.28)*(1-ease(.28,.49));
        break;
    case Action::Thrust:
        transition=.055;
        target.windup=1-ease(.025,.15);
        target.thrust=ease(.025,.205)*(1-ease(.26,.56));
        break;
    case Action::Block:
        transition=.16;
        target.block=1;
        break;
    }
    const double t=ease(0,transition);
    motion_={mix(start_.windup,target.windup,t),mix(start_.slash,target.slash,t),
             mix(start_.follow,target.follow,t),mix(start_.thrust,target.thrust,t),
             mix(start_.block,target.block,t)};
    return motion_;
}
}
