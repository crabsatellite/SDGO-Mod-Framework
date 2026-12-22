#pragma once
#include <array>
#include <cstdint>
#include <filesystem>

namespace native_display {
struct SoundScene {
    float rainfall=0, shore=0, wind=0, speed=0, submerged=0, gain=0;
};
class WeatherMixer {
public:
    static constexpr int Rate=44100;
    void Render(int16_t* buffer,unsigned frames,const SoundScene& scene);
private:
    float Random();
    float Noise();
    struct Band { float bass{},low{},mid{},high{}; };
    struct Drop { float current{},previous{},coefficient{},decay{},pan{},power{}; };
    std::array<Band,2> bands_{};
    std::array<Drop,24> drops_{};
    SoundScene smooth_;
    uint32_t state_=0x4af1827du;
    uint64_t sample_=0;
    unsigned next_=0;
    float gust_=0,swell_=0,impact_=0;
    bool immersed_=false;
};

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
