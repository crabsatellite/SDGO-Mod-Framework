#pragma once
#include <array>
#include <cstdint>
#include <vector>
#include <filesystem>

namespace native_display {
struct SoundScene {
    float rainfall=0, shore=0, wind=0, speed=0, submerged=0, gain=0;
};
class WeatherMixer {
public:
    static constexpr int Rate=44100;
    bool Load(const std::filesystem::path& sounds);
    void Reset();
    void Render(int16_t* buffer,unsigned frames,const SoundScene& scene);
private:
    std::array<std::vector<int16_t>,3> samples_;
    std::array<unsigned,3> cursors_{};
    SoundScene smooth_{};
    float filtered_[2]{},impact_{};
    bool immersed_{},started_{};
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
