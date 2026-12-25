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
    const wchar_t* names[]={L"rain.wav",L"wind.wav",L"water.wav",
        L"drops.wav",L"gust.wav",L"splash.wav"};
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
    voices_={};smooth_={};filtered_[0]=filtered_[1]=0;
    splash_=0;splashLevel_=0;swell_=swellGoal_=0;swellLeft_=0;
    started_=immersed_=false;
}
unsigned WeatherMixer::Random(){
    seed_^=seed_<<13;seed_^=seed_>>17;seed_^=seed_<<5;
    return seed_;
}
void WeatherMixer::Read(unsigned track,float* out) {
    const auto& data=samples_[track];
    out[0]=out[1]=0;
    if(data.empty())return;
    constexpr unsigned overlap=Rate*2;
    const unsigned length=unsigned(data.size()/2);
    auto& voice=voices_[track];
    if(!voice.span){
        voice={Random()%length,Random()%length,0,Rate*5+Random()%(Rate*6)};
    }
    const unsigned fadeAt=voice.span-overlap;
    float a=1,b=0;
    if(voice.age>=fadeAt){
        // Unrelated positions add in power, not amplitude.
        const float t=float(voice.age-fadeAt)/overlap;
        a=std::sqrt(1.f-t);b=std::sqrt(t);
    }
    for(int c=0;c<2;c++)out[c]=a*data[voice.at*2+c]+(b>0?b*data[voice.next*2+c]:0.f);
    voice.at=voice.at+1<length?voice.at+1:0;
    if(b>0)voice.next=voice.next+1<length?voice.next+1:0;
    if(++voice.age>=voice.span)
        voice={voice.next,Random()%length,0,Rate*5+Random()%(Rate*6)};
}
void WeatherMixer::Render(int16_t* buffer,unsigned frames,const SoundScene& scene) {
    const bool immersed=scene.submerged>.5f;
    // A camera bobbing at the surface must not restart the splash each time.
    if(started_ && immersed!=immersed_ && !samples_[Splash].empty() &&
       (!splashLevel_ || splash_>unsigned(Rate)*6/10)) {
        splash_=0;splashLevel_=immersed?1.05f:.55f;
    }
    started_=true;immersed_=immersed;
    auto approach=[](float& current,float goal,float rate){current+=(goal-current)*rate;};
    for(unsigned k=0;k<frames;k++){
        approach(smooth_.gain,scene.gain,.0014f);
        approach(smooth_.rainfall,scene.rainfall,.00021f);
        approach(smooth_.wind,scene.wind,.000075f);
        approach(smooth_.shore,scene.shore,.00016f);
        approach(smooth_.speed,scene.speed,.00018f);
        approach(smooth_.submerged,scene.submerged,.00038f);
        if(!swellLeft_){swellGoal_=(Random()%1000)*.001f;swellLeft_=Rate*2+Random()%(Rate*5);}
        --swellLeft_;
        approach(swell_,swellGoal_,.000022f);
        // A light breeze stays audible. The gust layer joins in stronger wind.
        const float breeze=std::sqrt(std::max(0.f,smooth_.wind));
        const float levels[]={
            smooth_.rainfall*(.70f+.16f*swell_),
            breeze*(.34f+.34f*swell_),
            smooth_.shore*(.71f+.24f*smooth_.speed),
            smooth_.rainfall*(.62f-.18f*swell_),
            breeze*smooth_.wind*std::max(0.f,swell_-.30f)*1.15f};
        float lr[2]{};
        for(unsigned i=0;i<Splash;i++){
            if(levels[i]<.0004f)continue;
            float sample[2];Read(i,sample);
            lr[0]+=levels[i]*sample[0];lr[1]+=levels[i]*sample[1];
        }
        float impact[2]{};
        if(splashLevel_>0){
            const auto& data=samples_[Splash];
            impact[0]=data[splash_*2]*splashLevel_;impact[1]=data[splash_*2+1]*splashLevel_;
            if(++splash_>=data.size()/2){splash_=0;splashLevel_=0;}
        }
        for(int c=0;c<2;c++){
            filtered_[c]+=(lr[c]-filtered_[c])*.068f;
            const float wet=smooth_.submerged;
            const float v=(lr[c]*(1-.96f*wet)+filtered_[c]*wet*.77f+impact[c])*smooth_.gain;
            // Round the rare peaks where several layers coincide.
            const float limit=26000.f,knee=17000.f,size=std::abs(v);
            const float shaped=size<=knee?size:knee+(limit-knee)*std::tanh((size-knee)/(limit-knee));
            buffer[k*2+c]=static_cast<int16_t>(std::copysign(shaped,v));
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

std::string Text(const std::filesystem::path& path) {
    std::ifstream stream(path,std::ios::binary);
    if(!stream)return {};
    std::string text(128*1024,'\0');
    stream.read(text.data(),text.size());text.resize(static_cast<size_t>(stream.gcount()));
    return text;
}
}
// Read only whether native effects are on. Unknown or muted settings are silent.
float EffectsAudible(const std::string& text) {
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
    return value>0?1.f:0.f;
}
float AmbienceGain(int level) {
    const float v=std::clamp(level,0,100)*.01f;
    return std::pow(v,1.7f);
}
void Ambience::Configure(const std::filesystem::path& client,int level) {
    config_=client/L"config.xml";
    output.mixer.Load(client/L"sdgo/mods/native_display/packs/cinematic-high/sounds");
    gain_=AmbienceGain(level);
    nextRead_=0;
}
void Ambience::Tick(SoundScene scene) {
    const auto now=GetTickCount64();
    if(now>=nextRead_){ effectLevel_=EffectsAudible(Text(config_));nextRead_=now+1900; }
    scene.gain=gain_*effectLevel_;
    if(scene.gain<=0 || (scene.rainfall+scene.wind+scene.shore+scene.submerged)<.01f) {Stop();return;}
    if(now<retry_)return;
    if(!output.device && !output.Open()){retry_=now+30000;return;}
    if(!output.Fill(scene)){Stop();retry_=now+30000;}
}
void Ambience::Stop(){output.Close();}
}
