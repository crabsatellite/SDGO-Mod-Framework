#include "ambience.h"
#include <windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <string>
#include <charconv>

namespace native_display {
bool WeatherMixer::Load(const std::filesystem::path& sounds) {
    Reset();
    bool complete=true;
    // Bundled stereo PCM. A missing track mutes just that layer.
    const wchar_t* names[]={L"rain.wav",L"wind.wav",L"water.wav"};
    for(unsigned i=0;i<samples_.size();i++){
        auto& data=samples_[i];data.clear();
        std::ifstream input(sounds/names[i],std::ios::binary|std::ios::ate);
        const std::streamoff length=input.tellg();
        if(!input || length<44+Rate*4 || length>44+Rate*4*60){complete=false;continue;}
        input.seekg(0);
        unsigned char hdr[44]{};
        auto u16=[&](int n){return unsigned(hdr[n])|(unsigned(hdr[n+1])<<8);};
        auto u32=[&](int n){return u16(n)|(u16(n+2)<<16);};
        if(!input.read(reinterpret_cast<char*>(hdr),44) ||
           std::memcmp(hdr,"RIFF",4) || std::memcmp(hdr+8,"WAVEfmt ",8) ||
           std::memcmp(hdr+36,"data",4) || u32(16)!=16 || u16(20)!=1 ||
           u16(22)!=2 || u32(24)!=Rate || u32(28)!=Rate*4 || u16(32)!=4 || u16(34)!=16 ||
           u32(40)%4 || static_cast<std::streamoff>(u32(40))+44!=length ||
           u32(4)!=u32(40)+36){complete=false;continue;}
        data.resize(u32(40)/sizeof(int16_t));
        if(!input.read(reinterpret_cast<char*>(data.data()),u32(40))){data.clear();complete=false;}
    }
    return complete;
}
void WeatherMixer::Reset(){
    cursors_={};smooth_={};filtered_[0]=filtered_[1]=impact_=0;
    started_=immersed_=false;
}
void WeatherMixer::Render(int16_t* buffer,unsigned frames,const SoundScene& scene) {
    const bool immersed=scene.submerged>.5f;
    if(started_ && immersed!=immersed)impact_=immersed?.74f:.48f;
    started_=true;immersed_=immersed;
    auto approach=[](float& current,float goal,float rate){current+=(goal-current)*rate;};
    for(unsigned k=0;k<frames;k++){
        approach(smooth_.gain,scene.gain,.0014f);
        approach(smooth_.rainfall,scene.rainfall,.00021f);
        approach(smooth_.wind,scene.wind,.000075f);
        approach(smooth_.shore,scene.shore,.00016f);
        approach(smooth_.speed,scene.speed,.00018f);
        approach(smooth_.submerged,scene.submerged,.00038f);
        impact_*=.99990f;
        const float levels[]={smooth_.rainfall*.83f,smooth_.wind*.62f,
            smooth_.shore*(.71f+.24f*smooth_.speed+impact_)};
        float lr[2]{};
        for(unsigned i=0;i<samples_.size();i++){
            const auto& data=samples_[i];
            if(data.empty()) continue;
            auto& at=cursors_[i];
            lr[0]+=levels[i]*data[at];lr[1]+=levels[i]*data[at+1];
            at+=2;
            if(at>=data.size())at=0;
        }
        for(int c=0;c<2;c++){
            filtered_[c]+=(lr[c]-filtered_[c])*.068f;
            const float wet=smooth_.submerged;
            const float v=(lr[c]*(1-.96f*wet)+filtered_[c]*wet*.77f)*smooth_.gain;
            buffer[k*2+c]=static_cast<int16_t>(std::clamp(v,-26500.f,26500.f));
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
        waveOutClose(device);device=nullptr;next=0;mixer.Reset();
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
    output.mixer.Load(client/L"sdgo/mods/native_display/packs/cinematic-high/sounds");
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
