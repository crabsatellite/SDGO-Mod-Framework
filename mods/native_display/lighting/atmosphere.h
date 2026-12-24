#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace sdgo::graphics {
enum class Hour { Auto, Dawn, Day, Dusk, Night, Random };
enum class Weather { Auto, Clear, Cloudy, Rain, Snow, Fog, Native, Random, Dust };

struct Environment {
    Hour hour = Hour::Day;
    Weather weather = Weather::Clear;
    bool space = false;
    float fog[3]{};
    float cover = .43f;
    float haze = .12f;
};

// Work from the actual scene, including owner maps. Dark fog in the city
// indicates night even when explosions and the directional key are warm.
inline Environment Classify(uint32_t fog, bool space, Hour time, Weather weather) {
    Environment out;
    const float r = out.fog[0] = ((fog >> 16) & 255) / 255.f;
    const float g = out.fog[1] = ((fog >> 8) & 255) / 255.f;
    const float b = out.fog[2] = (fog & 255) / 255.f;
    const float luma = r*.2126f + g*.7152f + b*.0722f;
    const float chroma = std::max({r,g,b}) - std::min({r,g,b});
    out.space = space;
    if (space) {
        out.hour = Hour::Night;
        out.cover = out.haze = 0;
        return out;
    }
    if (time == Hour::Auto) {
        if (fog && luma < .26f) time = Hour::Night;
        else if (r > b+.14f && g < .72f) time = Hour::Dusk;
        else if (r > g+.04f && b > g+.035f) time = Hour::Dawn;
        else time = Hour::Day;
    }
    if (weather == Weather::Auto) {
        weather = Weather::Clear;
        if (luma > .84f && chroma < .085f) weather = Weather::Fog;
        else if (luma > .32f && chroma < .115f) weather = Weather::Cloudy;
    }
    out.hour = time;
    out.weather = weather;
    switch (weather) {
    case Weather::Cloudy: out.cover=.79f; out.haze=.24f; break;
    case Weather::Rain: out.cover=.94f; out.haze=.42f; break;
    case Weather::Snow: out.cover=.86f; out.haze=.48f; break;
    case Weather::Dust: out.cover=.65f; out.haze=.56f; break;
    case Weather::Fog: out.cover=.87f; out.haze=.78f; break;
    default: out.cover=time==Hour::Night?.34f:.46f; break;
    }
    return out;
}
}
