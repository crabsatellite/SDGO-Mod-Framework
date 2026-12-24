#include "ambience.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace native_display;
int main(int argc,char** argv) {
    constexpr unsigned n=WeatherMixer::Rate;
    const auto clips=std::filesystem::path(WEATHER_AUDIO_DIR);
    WeatherMixer mixer;
    if(!mixer.Load(clips))throw std::runtime_error("missing or invalid PCM");
    WeatherMixer empty;
    if(empty.Load(clips/"absent"))throw std::runtime_error("missing tracks accepted");
    std::vector<int16_t> raw(n*2*14);
    auto part=[&](unsigned start,unsigned length,SoundScene opts) {
        auto data=raw.data()+start*n*2;
        mixer.Render(data,length*n,opts);
        double sum=0,delta=0;int peak=0;
        for (unsigned i=n/2;i<n*length;i++) {
            double l=data[i*2]/32768.,r=data[i*2+1]/32768.;
            sum+=l*l+r*r;delta+=std::abs(l-r);
            peak=std::max(peak,std::abs(int(data[i*2])));
        }
        double rms=std::sqrt(sum/(2*n*length-n));
        if (peak>26000)throw std::runtime_error("clipping");
        if (opts.gain && (rms<.003 || delta<.002*n)) throw std::runtime_error("missing ambience or stereo");
        if (!opts.gain && peak>0)throw std::runtime_error("mute");
        std::cout<<start<<"s rms="<<rms<<" peak="<<peak<<'\n';
        return rms;
    };
    part(0,1,{1,0,0,0,0,0});
    part(1,4,{1,.2f,.55f,.06f,0,1});
    part(5,4,{0,1,.18f,.7f,0,1});
    part(9,2,{0,.7f,.09f,0,1,1});
    part(11,2,{0,0,.68f,0,0,1});
    part(13,1,{});
    // Reproduce a short diagnostic session from relative mix changes.
    // No player, microphone or device access is involved.
    if (argc==3) {
        std::ifstream trace(argv[2]);
        unsigned ms=0;
        SoundScene scene{};
        WeatherMixer replay;
        if(!replay.Load(clips))throw std::runtime_error("missing clips");
        raw.clear();
        while(trace>>ms>>scene.rainfall>>scene.shore>>scene.wind>>scene.speed>>scene.submerged>>scene.gain){
            if(!ms || ms>5000 || raw.size()>2*n*120)throw std::runtime_error("trace duration");
            const unsigned frames=ms*n/1000;
            const auto offset=raw.size();
            raw.resize(offset+frames*2);
            replay.Render(raw.data()+offset,frames,scene);
        }
        if(!trace.eof() || raw.empty())throw std::runtime_error("invalid mix trace");
    }
    if (argc>1) {
        std::ofstream out(argv[1],std::ios::binary);
        auto u32=[&](uint32_t v){out.write(reinterpret_cast<char*>(&v),4);};
        auto u16=[&](uint16_t v){out.write(reinterpret_cast<char*>(&v),2);};
        auto bytes=uint32_t(raw.size()*2);
        out.write("RIFF",4);u32(bytes+36);out.write("WAVEfmt ",8);u32(16);u16(1);u16(2);
        u32(n);u32(n*4);u16(4);u16(16);out.write("data",4);u32(bytes);
        out.write(reinterpret_cast<const char*>(raw.data()),bytes);
        if (!out)throw std::runtime_error("write");
    }
}
