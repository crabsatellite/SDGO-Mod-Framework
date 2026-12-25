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
    auto level=[](const std::vector<int16_t>& v,double from,double to){
        double sum=0;const size_t a=size_t(from*n)*2,b=size_t(to*n)*2;
        for(size_t i=a;i<b;i++)sum+=double(v[i])*v[i];
        return std::sqrt(sum/double(b-a));
    };
    // Crossing the surface plays a splash once, in either direction, and
    // nothing when the camera simply stays in or out of the water.
    for(const bool entering:{true,false}) {
        WeatherMixer pool;pool.Load(clips);
        std::vector<int16_t> before(n*2),after(n*3*2);
        pool.Render(before.data(),n,{0,1,0,0,entering?0.f:1.f,1});
        pool.Render(after.data(),n*3,{0,1,0,0,entering?1.f:0.f,1});
        const double burst=level(after,0,.3),rest=level(after,2.2,3.);
        std::cout<<"surface "<<(entering?"entry":"exit")<<" burst="<<burst<<" settled="<<rest<<'\n';
        if(entering?burst<rest*2.2:burst<level(before,.5,1.)*1.4)throw std::runtime_error("no splash at the surface");
    }
    // Same scene, one clip length later: the output must not repeat.
    {
        WeatherMixer rain;rain.Load(clips);
        const unsigned clip=15*n;
        std::vector<int16_t> run(size_t(clip)*2*2+n*2);
        rain.Render(run.data(),clip*2+n,{1,0,0,0,0,1});
        double xy=0,xx=0,yy=0;
        for(size_t i=n*4;i<size_t(clip)*2;i+=2){
            const double x=run[i],y=run[i+size_t(clip)*2];xy+=x*y;xx+=x*x;yy+=y*y;
        }
        const double match=xy/std::sqrt(xx*yy);
        std::cout<<"repeat correlation="<<match<<'\n';
        if(match>.25)throw std::runtime_error("audible loop");
    }
    // Ambience has its own level. Quiet native effects do not scale it,
    // switched-off effects silence it.
    const auto volume=[](const char* value,const char* use){
        return EffectsAudible(std::string("<BGMVolume Value=\"4\" use=\"true\" /><EffectVolume Value=\"")+value+"\" use=\""+use+"\" />");
    };
    if(volume("28","true")!=1 || volume("100","true")!=1 || volume("0","true")!=0 ||
       volume("28","false")!=0 || volume("x","true")!=0 || EffectsAudible("")!=0)
        throw std::runtime_error("effects switch");
    if(AmbienceGain(0)!=0 || AmbienceGain(100)!=1 || AmbienceGain(-5)!=0 || !(AmbienceGain(30)<AmbienceGain(60)))
        throw std::runtime_error("ambience level");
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
