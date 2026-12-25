#pragma once
#include <array>
#include <cstdint>
#include <vector>
#include <filesystem>
#include <string>

namespace native_display {
struct SoundScene {
    float rainfall=0, shore=0, wind=0, speed=0, submerged=0, gain=0;
};
// Six bundled tracks. The loops are read by two overlapping heads that jump
// to a new place every few seconds, so no audible period remains.
class WeatherMixer {
public:
    static constexpr int Rate=44100;
    enum Track { Rain, Wind, Water, Drops, Gust, Splash, Tracks };
    bool Load(const std::filesystem::path& sounds);
    void Reset();
    void Render(int16_t* buffer,unsigned frames,const SoundScene& scene);
private:
    struct Voice { unsigned at{},next{},age{},span{}; };
    unsigned Random();
    void Read(unsigned track,float* out);
    std::array<std::vector<int16_t>,Tracks> samples_;
    std::array<Voice,Splash> voices_{};
    unsigned splash_{};
    float splashLevel_{};
    unsigned seed_=0x5d2f1u;
    float swell_{},swellGoal_{};
    unsigned swellLeft_{};
    SoundScene smooth_{};
    float filtered_[2]{};
    bool immersed_{},started_{};
};
// 1 when the player hears effects at all, 0 when they are switched off.
float EffectsAudible(const std::string& config);
// The slider is perceptual: half way sounds about half as loud.
float AmbienceGain(int level);

class Ambience {
public:
    void Configure(const std::filesystem::path& client,int level);
    void Tick(SoundScene scene);
    void Stop();
private:
    std::filesystem::path config_;
    float gain_{},effectLevel_{};
    uint64_t nextRead_{},retry_{};
};
}
