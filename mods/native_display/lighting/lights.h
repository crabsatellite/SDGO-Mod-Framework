#pragma once
#include "world.h"
#include <algorithm>
#include <cmath>

namespace sdgo::graphics {
// Follows lights that the game draws anew each frame. A flash used to end
// within one frame, and the ground around it seemed to gain a shadow. Lights
// keep their identity here, so they rise and fall over time.
class LightTracker {
public:
    struct Timing { float join, rise, hold, fall; }; // world units, seconds
    struct Track { SceneLight light; float level{}, idle{}; bool seen{}; };
    explicit LightTracker(Timing timing) : timing_(timing) {}
    void Update(const std::vector<SceneLight>& now, float dt) {
        for (auto& t:tracks_) { t.seen=false; t.idle+=dt; }
        sums_.assign(tracks_.size(),{});
        for (const auto& light:now) {
            std::size_t best=tracks_.size(); float nearest=timing_.join*timing_.join;
            for (std::size_t i=0;i<tracks_.size();++i) {
                float d=0;
                for (int k=0;k<3;++k) { const float a=tracks_[i].light.xyz[k]-light.xyz[k]; d+=a*a; }
                if (d<nearest) { nearest=d; best=i; }
            }
            if (best==tracks_.size()) {
                if (tracks_.size()>=256) continue;
                tracks_.push_back({light}); sums_.emplace_back();
            }
            auto& s=sums_[best];
            for (int k=0;k<3;++k) { s.xyz[k]+=light.xyz[k]; s.rgb[k]+=light.rgb[k]; }
            s.radius=std::max(s.radius,light.radius); s.strength=std::max(s.strength,light.strength); ++s.count;
            tracks_[best].seen=true; tracks_[best].idle=0;
        }
        for (std::size_t i=0;i<tracks_.size();++i) {
            auto& t=tracks_[i]; const auto& s=sums_[i];
            if (t.seen) {
                const float ease=t.level>0?std::min(1.f,dt*14.f):1.f;
                for (int k=0;k<3;++k) {
                    t.light.xyz[k]=s.xyz[k]/s.count;
                    t.light.rgb[k]+=(s.rgb[k]/s.count-t.light.rgb[k])*ease;
                }
                t.light.radius+=(s.radius-t.light.radius)*ease;
                t.light.strength+=(s.strength-t.light.strength)*ease;
                t.level=std::min(1.f,t.level+dt/timing_.rise);
            } else if (t.idle>timing_.hold) t.level-=dt/timing_.fall;
        }
        tracks_.erase(std::remove_if(tracks_.begin(),tracks_.end(),[](const Track& t){return !t.seen && t.level<=0;}),tracks_.end());
    }
    const std::vector<Track>& Tracks() const { return tracks_; }
    void Clear() { tracks_.clear(); }
private:
    struct Sum { float xyz[3]{}, rgb[3]{}, radius{}, strength{}; int count{}; };
    Timing timing_;
    std::vector<Track> tracks_;
    std::vector<Sum> sums_;
};
// A property the game sets again for each object can be wrong for a frame.
// Accept a different value only after it has stayed for a while.
template<class T> class Steady {
    T value_{}, next_{};
    float age_{};
    bool set_=false;
public:
    template<class Same> const T& Update(const T& now, float elapsed, float patience, Same same) {
        if (!set_ || same(value_,now)) { value_=now; set_=true; age_=0; return value_; }
        age_=age_>0 && same(next_,now)?age_+elapsed:std::max(elapsed,1e-6f);
        next_=now;
        if (age_>=patience) { value_=now; age_=0; }
        return value_;
    }
    void Reset() { set_=false; age_=0; }
};
}
