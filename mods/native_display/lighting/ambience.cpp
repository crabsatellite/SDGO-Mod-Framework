#include "ambience.h"
#include <windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <string>
#include <charconv>

namespace native_display {
float WeatherMixer::Random() {
    state_^=state_<<13;state_^=state_>>17;state_^=state_<<5;
    return (state_>>8)*(1.f/16777216.f);
}
float WeatherMixer::Noise(){return 2*Random()-1;}
void WeatherMixer::Render(int16_t* buffer,unsigned frames,const SoundScene& scene) {
    auto approach=[](float& current,float goal,float rate){current+=(goal-current)*rate;};
    const bool immersed=scene.submerged>.5f;
    if(sample_ && immersed!=immersed_)impact_=immersed?1.f:.62f;
    immersed_=immersed;
    for(unsigned k=0;k<frames;k++,sample_++) {
        impact_*=.999875f;
        if(impact_<.0001f)impact_=0;
        approach(smooth_.gain,scene.gain,.0014f);
        approach(smooth_.rainfall,scene.rainfall,.00017f);
        approach(smooth_.shore,scene.shore,.00011f);
        approach(smooth_.wind,scene.wind,.00008f);
        approach(smooth_.speed,scene.speed,.00021f);
        approach(smooth_.submerged,scene.submerged,.00027f);
        if((sample_&63)==0) {
            const float s=float(sample_%(Rate*600))/Rate;
            gust_=.82f+.11f*std::sin(s*1.16f)+.07f*std::sin(s*.564f);
            swell_=.52f+.28f*std::sin(s*1.68f)+.20f*std::sin(s*2.74f);
        }
        // Independent impacts excite damped resonances instead of looping a recording.
        if(Random()*Rate < 78.f*smooth_.rainfall+23.f*smooth_.shore*(swell_+smooth_.speed)+impact_*132.f) {
            Drop& drop=drops_[next_++%drops_.size()];
            const bool water=Random()<.65f*smooth_.shore+impact_;
            float freq=water?460.f+Random()*810.f:1280.f+Random()*3810.f;
            float radians=freq*(6.2831853f/Rate);
            drop.decay=water?.9967f+.00175f*Random():.982f+.015f*Random();
            drop.coefficient=2.f*drop.decay*std::cos(radians);
            drop.current=std::sin(radians);
            drop.previous=0;drop.pan=.06f+.88f*Random();
            float a=Random();
            drop.power=(water?.138f:.095f)*(.18f+.82f*a*a);
        }
        float stereo[2]={};
        for(auto& drop:drops_) {
            if(drop.power==0)continue;
            const float next=drop.coefficient*drop.current-drop.decay*drop.decay*drop.previous;
            stereo[0]+=drop.power*drop.current*(1-drop.pan);
            stereo[1]+=drop.power*drop.current*drop.pan;
            drop.previous=drop.current;drop.current=next;
            if(std::abs(next)+std::abs(drop.previous)<.00001f) drop.power=0;
        }
        for(int j=0;j<2;j++) {
            Band& band=bands_[j];
            const float white=Noise();
            approach(band.high,white,.67f);
            approach(band.mid,band.high,.278f);
            approach(band.low,band.mid,.047f);
            approach(band.bass,band.low,.014f);
            float downpour=((band.high-band.mid)*.045f+(band.mid-band.low)*.148f+band.low*.235f);
            float spray=(band.mid-band.low)*(.07f+.085f*smooth_.speed);
            float surf=band.low*.28f*swell_+spray*(.26f+swell_);
            float breeze=(band.low-band.bass)*.18f+band.bass*.24f;
            const float mix=stereo[j]+smooth_.rainfall*downpour*gust_+smooth_.shore*surf+smooth_.wind*breeze*gust_;
            const float splash=(band.bass*.86f+band.low*.43f+(band.mid-band.low)*.128f)*impact_;
            const float filtered=mix*(1-.91f*smooth_.submerged)+band.bass*.36f*smooth_.submerged+splash;
            const float value=std::clamp(filtered*smooth_.gain,-.82f,.82f);
            buffer[k*2+j]=static_cast<int16_t>(value*32767);
        }
    }
}

namespace {
// Keep about 105 ms queued so water entry does not trail the camera
// by a quarter second. Four blocks cover short frame-time spikes.
constexpr unsigned Samples=1152;
struct AudioBlock { WAVEHDR hdr{}; std::array<int16_t,Samples*2> data{}; };
struct Output {
    HWAVEOUT device{};
    std::array<AudioBlock,4> buffers{};
    unsigned next=0;
    WeatherMixer mixer;
    bool Open() {
        WAVEFORMATEX format{WAVE_FORMAT_PCM,2,WeatherMixer::Rate,WeatherMixer::Rate*4,4,16,0};
        if(waveOutOpen(&device,WAVE_MAPPER,&format,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR) {
            device=nullptr;return false;
        }
        for(auto& b:buffers){
            b.hdr={};b.hdr.lpData=reinterpret_cast<LPSTR>(b.data.data());b.hdr.dwBufferLength=sizeof(b.data);
            if(waveOutPrepareHeader(device,&b.hdr,sizeof(b.hdr))!=MMSYSERR_NOERROR) {
                Close();return false;
            }
        }
        return true;
    }
    void Close() {
        if(!device)return;
        waveOutReset(device);
        for(auto& b:buffers)if(b.hdr.dwFlags&WHDR_PREPARED)waveOutUnprepareHeader(device,&b.hdr,sizeof(b.hdr));
        waveOutClose(device);device=nullptr;next=0;mixer={};
    }
    bool Fill(const SoundScene& scene) {
        for(unsigned j=0;j<buffers.size();j++) {
            auto& block=buffers[next];
            if(block.hdr.dwFlags&WHDR_INQUEUE)break;
            mixer.Render(block.data.data(),Samples,scene);
            if(waveOutWrite(device,&block.hdr,sizeof(block.hdr))!=MMSYSERR_NOERROR)return false;
            next=(next+1)%buffers.size();
        }
        return true;
    }
};
Output output;

// Read only the native effects volume. Unknown/disabled settings are silent.
float Volume(const std::filesystem::path& path) {
    std::ifstream stream(path,std::ios::binary);
    if(!stream)return 0.f;
    std::string text(128*1024,'\0');
    stream.read(text.data(),text.size());text.resize(static_cast<size_t>(stream.gcount()));
    const auto start=text.find("<EffectVolume");
    if(start==std::string::npos)return 0.f;
    const auto end=text.find('>',start);
    if(end==std::string::npos || end-start>512)return 0.f;
    const auto tag=text.substr(start,end-start);
    if(tag.find("use=\"true\"")==std::string::npos)return 0.f;
    auto v=tag.find("Value=\"");if(v==std::string::npos)return 0.f;
    v+=7;
    int value=0;
    auto result=std::from_chars(tag.data()+v,tag.data()+tag.size(),value);
    if(result.ec!=std::errc{} || result.ptr==tag.data()+tag.size() || *result.ptr!='"')return 0.f;
    return std::clamp(value,0,100)*.01f;
}
}
void Ambience::Configure(const std::filesystem::path& client,int level) {
    config_=client/L"config.xml";
    gain_=std::clamp(level,0,100)*.01f;
    nextRead_=0;
}
void Ambience::Tick(SoundScene scene) {
    const auto now=GetTickCount64();
    if(now>=nextRead_){ effectLevel_=Volume(config_);nextRead_=now+1900; }
    scene.gain=gain_*effectLevel_;
    if(scene.gain<=0 || (scene.rainfall+scene.wind+scene.shore+scene.submerged)<.01f) {Stop();return;}
    if(now<retry_)return;
    if(!output.device && !output.Open()){retry_=now+30000;return;}
    if(!output.Fill(scene)){Stop();retry_=now+30000;}
}
void Ambience::Stop(){output.Close();}
}
