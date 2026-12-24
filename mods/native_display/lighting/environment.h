#pragma once
#include "atmosphere.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace sdgo::graphics {
enum class Zone : uint32_t { Outdoor, Indoor, Submerged, Space, Desert, Polar, City };
enum class SkyMode : uint32_t { Auto, Native, Dynamic, Custom };

// Fixed-width cache record. Never interpret owner input as a path or shader.
struct Profile {
    uint32_t number{},zone{},sky{},hour{},weather{},dynamic{},interval=150,chance=25,shadows=2,flags{};
    float sun=1,ambient=1,clouds=1,height=1,speed=1,reflection=1,waves=1,wet=1;
    float rainVolume=.88f,windVolume=.47f,waterVolume=.86f;
    bool Valid() const {
        if(number>255 || zone>6 || sky>3 || hour>5 || weather>8 || dynamic>1 ||
           interval<30 || interval>900 || chance>100 || shadows>2 || flags>15 || (flags&3)>2)return false;
        auto valid=[](float v,float high){return std::isfinite(v)&&v>=0 && v<=high;};
        return valid(sun,2)&&valid(ambient,2)&&ambient>=.1f&&valid(clouds,1.8f)&&
            valid(height,2.5f)&&height>=.4f&&valid(speed,3)&&valid(reflection,1.5f)&&
            valid(waves,2)&&valid(wet,1.5f)&&valid(rainVolume,1)&&valid(windVolume,1)&&valid(waterVolume,1);
    }
    bool Protected() const {return zone>=1 && zone<=3;}
    bool CanSky() const {return !Protected() && sky!=uint32_t(SkyMode::Native);}
    bool MissingSky() const {return (flags&4u)!=0;}
};
static_assert(sizeof(Profile)==84);

struct WeatherSample {
    Environment air{};
    float rain{}, snow{}, dust{}, wind{};
    bool customPrecipitation{};
};
inline unsigned MixSeed(unsigned v){
    v^=v>>16;v*=0x7feb352du;v^=v>>15;v*=0x846ca68bu;return v^(v>>16);
}

inline Weather SampleWeather(const Profile& p,Weather choice,Weather original,unsigned key,unsigned epoch) {
    const bool dry=p.zone==unsigned(Zone::Desert);
    const bool polar=p.zone==unsigned(Zone::Polar);
    if(choice==Weather::Native)return original;
    if(!epoch && choice!=Weather::Auto && choice!=Weather::Random)return choice;
    if(!epoch && choice==Weather::Auto && ((p.flags&8u)!=0 || original==Weather::Snow || original==Weather::Fog))
        return original;
    const auto roll=MixSeed(key+epoch*374761393u);
    if(roll%100<p.chance)return polar ? Weather::Snow : Weather::Rain;
    if(choice==Weather::Auto && !epoch)return original;
    unsigned n=(roll/100)%10;
    if(dry)return n<4?Weather::Dust:n<9?Weather::Clear:Weather::Cloudy;
    if(p.zone==unsigned(Zone::City))return Weather::Clear;
    return n<5?Weather::Clear:n<9?Weather::Cloudy:Weather::Fog;
}

inline WeatherSample Evaluate(const Profile& p,uint32_t fog,bool space,Hour requestedHour,Weather requestedWeather,
                             unsigned seed,float seconds,bool diagnostic=false) {
    const auto key=MixSeed(seed^p.number);
    Hour hour=p.hour?Hour(p.hour):requestedHour;
    Weather choice=p.weather?Weather(p.weather):requestedWeather;
    if(diagnostic){hour=requestedHour;choice=requestedWeather;}
    if(hour==Hour::Random)hour=Hour(1+MixSeed(key+97u)%4);
    const bool orbital=space||p.zone==unsigned(Zone::Space);
    if(p.Protected() || orbital)return {Classify(fog,orbital,hour,Weather::Clear)};
    auto original=Classify(fog,false,hour,Weather::Auto).weather;
    if(p.zone==unsigned(Zone::Polar) && (p.flags&8u))original=Weather::Snow;
    if(p.zone==unsigned(Zone::Desert))original=Weather::Clear;
    bool animate=p.dynamic && !diagnostic && choice!=Weather::Native;
    unsigned epoch=animate?static_cast<unsigned>(seconds/p.interval):0;
    const auto at=[&](unsigned i){
        const Weather weather=SampleWeather(p,choice,original,key,i);
        WeatherSample result;
        result.air=Classify(fog,false,hour,weather);
        const bool native=choice==Weather::Native || (choice==Weather::Auto && !i && (p.flags&8u));
        result.rain=weather==Weather::Rain?1.f:0.f;
        result.snow=weather==Weather::Snow && !native?1.f:0.f;
        result.dust=weather==Weather::Dust?1.f:0.f;
        result.wind=native && choice==Weather::Native?0.f:
            weather==Weather::Rain?.92f:weather==Weather::Snow?.64f:weather==Weather::Dust?1.f:
            weather==Weather::Cloudy?.30f:.12f;
        result.customPrecipitation=result.rain>0 || result.snow>0 || result.dust>0;
        return result;
    };
    auto now=at(epoch);
    if(epoch){
        auto last=at(epoch-1);
        float blend=std::clamp((seconds-epoch*p.interval)/12.f,0.f,1.f);
        blend=blend*blend*(3.f-2.f*blend);
        auto fade=[blend](float a,float b){return a+(b-a)*blend;};
        now.air.cover=fade(last.air.cover,now.air.cover);
        now.air.haze=fade(last.air.haze,now.air.haze);
        now.rain=fade(last.rain,now.rain);
        now.snow=fade(last.snow,now.snow);
        now.dust=fade(last.dust,now.dust);
        now.wind=fade(last.wind,now.wind);
        now.customPrecipitation=now.rain+now.snow+now.dust>.001f;
    }
    return now;
}
}
