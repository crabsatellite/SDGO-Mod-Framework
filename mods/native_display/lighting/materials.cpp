#include "materials.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace fs = std::filesystem;
namespace sdgo::graphics {
namespace {
// Stored on the texture itself, so the answer disappears together with it and
// a recycled address can never inherit another picture's material.
const GUID kFingerprint = { 0x1c0f6f0e, 0x7d1b, 0x4a55, { 0x9b, 0x43, 0x5d, 0x6a, 0x0e, 0x21, 0xc7, 0x94 } };
constexpr size_t kHashPerFrame = 6u << 20, kUploadPerFrame = 12u << 20;
constexpr size_t kMaxRequests = 3;
UINT RowBytes(D3DFORMAT format, UINT width) {
    switch (format) {
    case D3DFMT_A8R8G8B8: case D3DFMT_X8R8G8B8: return width*4;
    case D3DFMT_R5G6B5: case D3DFMT_X1R5G5B5: case D3DFMT_A1R5G5B5: case D3DFMT_A4R4G4B4: return width*2;
    case D3DFMT_DXT1: return std::max(1u,(width+3)/4)*8;
    case D3DFMT_DXT2: case D3DFMT_DXT3: case D3DFMT_DXT4: case D3DFMT_DXT5: return std::max(1u,(width+3)/4)*16;
    default: return 0;
    }
}
bool Compressed(D3DFORMAT f) { return f==D3DFMT_DXT1||f==D3DFMT_DXT2||f==D3DFMT_DXT3||f==D3DFMT_DXT4||f==D3DFMT_DXT5; }
UINT Rows(D3DFORMAT format, UINT height) { return Compressed(format)?std::max(1u,(height+3)/4):height; }
size_t LevelBytes(D3DFORMAT f, UINT w, UINT h) { return size_t(RowBytes(f,w))*Rows(f,h); }
bool Key(const std::wstring& name, std::uint64_t& key) {
    if (name.size()<17 || name[16]!=L'.') return false;
    key=0;
    for (int i=0;i<16;++i) {
        const wchar_t c=name[i];
        const int v=c>=L'0'&&c<=L'9'?c-L'0':c>=L'a'&&c<=L'f'?c-L'a'+10:-1;
        if (v<0) return false;
        key=key<<4|unsigned(v);
    }
    return key!=0;
}
std::string Hex(std::uint64_t key) {
    char text[17]; sprintf_s(text,"%016llx",static_cast<unsigned long long>(key)); return text;
}
}

struct Materials::Request {
    std::uint64_t key{};
    bool surface{};
    HANDLE file=INVALID_HANDLE_VALUE;
    OVERLAPPED io{};
    std::vector<BYTE> data;
    bool started{};
    ~Request() {
        if (file==INVALID_HANDLE_VALUE) return;
        DWORD done=0;
        // The kernel owns the buffer until the read ends.
        if (started) { CancelIoEx(file,&io); GetOverlappedResult(file,&io,&done,TRUE); }
        if (io.hEvent) CloseHandle(io.hEvent);
        CloseHandle(file);
    }
    bool Start(const fs::path& path) {
        file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
        LARGE_INTEGER size{};
        if (file==INVALID_HANDLE_VALUE || !GetFileSizeEx(file,&size) || size.QuadPart<128 || size.QuadPart>(24<<20)) return false;
        io.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if (!io.hEvent) return false;
        data.resize(size_t(size.QuadPart));
        started=ReadFile(file,data.data(),DWORD(data.size()),nullptr,&io) || GetLastError()==ERROR_IO_PENDING;
        return started;
    }
};

bool ParseDds(const BYTE* data, size_t size, DdsImage& out) {
    DWORD h[32];
    if (!data || size<128) return false;
    std::memcpy(h,data,128);
    if (h[0]!=0x20534444 || h[1]!=124 || h[19]!=32 || !(h[20]&4)) return false;
    DdsImage image;
    image.format=D3DFORMAT(h[21]);
    if (image.format!=D3DFMT_DXT1 && image.format!=D3DFMT_DXT5) return false;
    image.height=h[3];image.width=h[4];image.levels=std::max<DWORD>(1,h[7]);image.offset=128;
    auto power=[](UINT v){return v>=4 && v<=4096 && !(v&(v-1));};
    if (!power(image.width) || !power(image.height) || image.levels>13) return false;
    UINT full=1;
    for (UINT v=std::max(image.width,image.height);v>1;v/=2) ++full;
    if (image.levels>full) return false;
    size_t need=128;
    for (UINT l=0;l<image.levels;++l) need+=LevelBytes(image.format,std::max(1u,image.width>>l),std::max(1u,image.height>>l));
    if (size<need) return false;
    out=image;
    return true;
}

std::uint64_t FingerprintPixels(UINT width, UINT height, D3DFORMAT format, const BYTE* bits, UINT pitch) {
    const UINT bytes=RowBytes(format,width);
    if (!bytes || !bits || pitch<bytes) return 0;
    std::uint64_t hash=0xcbf29ce484222325ull;
    auto mix=[&](std::uint64_t v) { hash=(hash^v)*0x100000001b3ull; hash^=hash>>32; };
    mix(std::uint64_t(width)<<32|height); mix(DWORD(format));
    const UINT rows=Rows(format,height);
    for (UINT y=0;y<rows;++y) {
        const BYTE* row=bits+size_t(y)*pitch;
        UINT x=0;
        for (;x+8<=bytes;x+=8) { std::uint64_t v; std::memcpy(&v,row+x,8); mix(v); }
        if (x<bytes) { std::uint64_t v=0; std::memcpy(&v,row+x,bytes-x); mix(v); }
    }
    return hash?hash:1;
}

bool CreateGrain(IDirect3DDevice9* device, IDirect3DTexture9** out) {
    constexpr int size=256;
    auto random=[](unsigned x,unsigned y,unsigned salt) {
        unsigned v=x*374761393u+y*668265263u+salt*2246822519u;
        v=(v^(v>>13))*1274126177u; return float((v^(v>>16))&0xffff)/65535.f;
    };
    // Periodic value noise, so the tile has no visible border.
    auto noise=[&](float x,float y,int period,unsigned salt) {
        const int ix=int(std::floor(x)),iy=int(std::floor(y));
        float fx=x-ix,fy=y-iy; fx=fx*fx*(3-2*fx); fy=fy*fy*(3-2*fy);
        auto at=[&](int a,int b){return random(unsigned((a%period+period)%period),unsigned((b%period+period)%period),salt);};
        return (at(ix,iy)*(1-fx)+at(ix+1,iy)*fx)*(1-fy)+(at(ix,iy+1)*(1-fx)+at(ix+1,iy+1)*fx)*fy;
    };
    std::vector<float> height(size*size),wear(size*size);
    for (int y=0;y<size;++y) for (int x=0;x<size;++x) {
        float h=0,gain=.5f;
        for (int o=0;o<4;++o) { const int period=8<<o; h+=gain*noise(float(x)*period/size,float(y)*period/size,period,unsigned(o)); gain*=.55f; }
        height[y*size+x]=h/.98f;
        const float a=noise(float(x)*5/size,float(y)*5/size,5,17);
        wear[y*size+x]=std::clamp((a*.65f+h*.35f-.42f)*2.6f,0.f,1.f);
    }
    // Short shallow scratches in a few directions.
    for (unsigned i=0;i<90;++i) {
        const float angle=random(i,3,41)*6.2831853f,length=10+random(i,5,43)*46;
        const float px=random(i,7,47)*size,py=random(i,11,53)*size,depth=.05f+.11f*random(i,13,59);
        for (float t=0;t<length;t+=.5f) {
            const int x=int(px+std::cos(angle)*t)&(size-1),y=int(py+std::sin(angle)*t)&(size-1);
            const float fade=1-std::abs(2*t/length-1);
            height[y*size+x]=std::max(0.f,height[y*size+x]-depth*fade*.5f);
        }
    }
    Microsoft::WRL::ComPtr<IDirect3DTexture9> texture;
    if (FAILED(device->CreateTexture(size,size,0,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&texture,nullptr))) return false;
    std::vector<std::array<float,4>> level(size*size);
    for (int y=0;y<size;++y) for (int x=0;x<size;++x) {
        auto h=[&](int a,int b){return height[(b&(size-1))*size+(a&(size-1))];};
        level[y*size+x]={h(x-1,y)-h(x+1,y),h(x,y-1)-h(x,y+1),h(x,y),wear[y*size+x]};
    }
    int edge=size;
    for (UINT l=0;l<texture->GetLevelCount();++l) {
        D3DLOCKED_RECT lock{};
        if (FAILED(texture->LockRect(l,&lock,nullptr,0))) return false;
        for (int y=0;y<edge;++y) for (int x=0;x<edge;++x) {
            const auto& v=level[y*edge+x];
            auto byte=[](float f){return DWORD(std::clamp(f,0.f,1.f)*255+.5f);};
            reinterpret_cast<DWORD*>(static_cast<BYTE*>(lock.pBits)+y*lock.Pitch)[x]=
                byte(v[3])<<24|byte(v[0]*2+.5f)<<16|byte(v[1]*2+.5f)<<8|byte(v[2]);
        }
        texture->UnlockRect(l);
        const int next=std::max(1,edge/2);
        std::vector<std::array<float,4>> smaller(next*next);
        for (int y=0;y<next;++y) for (int x=0;x<next;++x) for (int c=0;c<4;++c)
            smaller[y*next+x][c]=(level[(y*2)*edge+x*2][c]+level[(y*2)*edge+std::min(edge-1,x*2+1)][c]+
                level[std::min(edge-1,y*2+1)*edge+x*2][c]+level[std::min(edge-1,y*2+1)*edge+std::min(edge-1,x*2+1)][c])*.25f;
        level=std::move(smaller); edge=next;
    }
    *out=texture.Detach();
    return true;
}

Materials::Materials()=default;
Materials::~Materials()=default;

void Materials::Open(const fs::path& root, size_t budget, bool trace, std::function<void(const std::string&)> log) {
    files_.clear(); entries_.clear(); known_.clear(); requests_.clear();
    resident_=0; budget_=budget; trace_=trace; log_=std::move(log);
    std::error_code ec;
    std::vector<fs::path> packs;
    for (fs::directory_iterator it(root,ec),end;!ec && it!=end;it.increment(ec))
        if (it->is_directory(ec) && !it->is_symlink(ec)) packs.push_back(it->path());
    std::sort(packs.begin(),packs.end());
    for (const auto& pack:packs) {
        std::error_code inner;
        for (fs::directory_iterator it(pack,inner),end;!inner && it!=end;it.increment(inner)) {
            const auto name=it->path().filename().wstring();
            std::uint64_t key=0;
            if (!Key(name,key) || files_.size()>=16384) continue;
            const auto kind=name.substr(16);
            const bool color=kind==L".color.dds";
            if (!color && kind!=L".surface.dds") continue;
            const auto bytes=it->file_size(inner);
            if (inner || bytes>(24u<<20)) { inner.clear(); continue; }
            auto& files=files_[key];
            auto& path=color?files.color:files.surface;
            if (path.empty()) { path=it->path(); files.bytes+=size_t(bytes); }
        }
    }
    if (log_) log_("materials: packs="+std::to_string(packs.size())+" refined textures="+std::to_string(files_.size())+
                   " budget="+std::to_string(budget_>>20)+" MiB");
}

void Materials::Evict(size_t incoming) {
    while (resident_ && resident_+incoming>budget_) {
        auto oldest=entries_.end();
        for (auto it=entries_.begin();it!=entries_.end();++it)
            if (it->second.bytes && !it->second.pending && (oldest==entries_.end() || it->second.lastFrame<oldest->second.lastFrame)) oldest=it;
        // Everything resident is on screen. Keep it instead of cycling.
        if (oldest==entries_.end() || frame_-oldest->second.lastFrame<120) return;
        resident_-=oldest->second.bytes;
        entries_.erase(oldest);
    }
}

void Materials::Queue(std::uint64_t key, const Files& files) {
    if (requests_.size()+2>kMaxRequests*2) return;
    if (resident_+files.bytes>budget_) {
        // Look for something to drop once per frame, not once per draw.
        if (evicted_==frame_) return;
        evicted_=frame_;
        Evict(files.bytes);
        if (resident_+files.bytes>budget_) return;
    }
    auto& entry=entries_[key];
    entry.requested=true; entry.lastFrame=frame_;
    for (const bool surface:{false,true}) {
        const auto& path=surface?files.surface:files.color;
        if (path.empty()) continue;
        auto& request=requests_.emplace_back();
        request.key=key; request.surface=surface;
        if (request.Start(path)) ++entry.pending;
        else { if (log_) log_("materials: cannot read "+Hex(key)); requests_.pop_back(); }
    }
}

void Materials::Upload(IDirect3DDevice9* device) {
    size_t uploaded=0;
    for (auto it=requests_.begin();it!=requests_.end() && uploaded<kUploadPerFrame;) {
        if (!HasOverlappedIoCompleted(&it->io)) { ++it; continue; }
        DWORD got=0;
        const bool read=GetOverlappedResult(it->file,&it->io,&got,FALSE) && got==it->data.size();
        it->started=false;
        auto found=entries_.find(it->key);
        DdsImage image;
        bool ok=read && found!=entries_.end() && ParseDds(it->data.data(),it->data.size(),image) &&
                (!it->surface || image.format==D3DFMT_DXT5);
        Ref<IDirect3DTexture9> staging,texture;
        // Default-pool storage keeps no copy in the client's 32-bit address space.
        ok=ok && SUCCEEDED(device->CreateTexture(image.width,image.height,image.levels,0,image.format,D3DPOOL_SYSTEMMEM,&staging,nullptr)) &&
           SUCCEEDED(device->CreateTexture(image.width,image.height,image.levels,0,image.format,D3DPOOL_DEFAULT,&texture,nullptr));
        size_t offset=image.offset,total=0;
        for (UINT level=0;ok && level<image.levels;++level) {
            const UINT w=std::max(1u,image.width>>level),h=std::max(1u,image.height>>level);
            const UINT row=RowBytes(image.format,w),rows=Rows(image.format,h);
            D3DLOCKED_RECT lock{};
            if (FAILED(staging->LockRect(level,&lock,nullptr,0))) { ok=false; break; }
            for (UINT y=0;y<rows;++y) std::memcpy(static_cast<BYTE*>(lock.pBits)+size_t(y)*lock.Pitch,it->data.data()+offset+size_t(y)*row,row);
            staging->UnlockRect(level);
            offset+=size_t(row)*rows; total+=size_t(row)*rows;
        }
        ok=ok && SUCCEEDED(device->UpdateTexture(staging.Get(),texture.Get()));
        if (found!=entries_.end()) {
            auto& entry=found->second;
            if (entry.pending) --entry.pending;
            if (ok) {
                (it->surface?entry.surface:entry.color)=texture;
                entry.bytes+=total; resident_+=total;
            }
        }
        if (!ok && log_) log_("materials: ignored damaged file for "+Hex(it->key));
        uploaded+=it->data.size();
        it=requests_.erase(it);
    }
}

void Materials::Begin(IDirect3DDevice9* device) {
    ++frame_; hashed_=0;
    if (device) Upload(device);
    if (frame_%64==0) for (auto it=known_.begin();it!=known_.end();) {
        // The caller drops its reference after a few unused frames.
        if (frame_-it->second.lastFrame>4) it=known_.erase(it); else ++it;
    }
}

Material Materials::Find(IDirect3DBaseTexture9* base, bool unit) {
    Material result;
    if (!base) return result;
    auto known=known_.find(base);
    if (known==known_.end() || frame_-known->second.lastFrame>4) {
        auto* texture=static_cast<IDirect3DTexture9*>(base);
        D3DSURFACE_DESC desc{};
        if (FAILED(texture->GetLevelDesc(0,&desc))) return result;
        Known item; item.width=desc.Width; item.height=desc.Height;
        DWORD size=sizeof(item.key);
        if (FAILED(texture->GetPrivateData(kFingerprint,&item.key,&size)) || size!=sizeof(item.key)) {
            item.key=0;
            const size_t bytes=LevelBytes(desc.Format,desc.Width,desc.Height);
            const bool fixed=desc.Pool==D3DPOOL_MANAGED && !(desc.Usage&(D3DUSAGE_DYNAMIC|D3DUSAGE_RENDERTARGET));
            if (fixed && bytes && bytes<=(24u<<20)) {
                if (hashed_ && hashed_+bytes>kHashPerFrame) { result.width=desc.Width; result.height=desc.Height; return result; }
                hashed_+=bytes;
                D3DLOCKED_RECT lock{};
                if (SUCCEEDED(texture->LockRect(0,&lock,nullptr,D3DLOCK_READONLY|D3DLOCK_NO_DIRTY_UPDATE))) {
                    item.key=FingerprintPixels(desc.Width,desc.Height,desc.Format,static_cast<const BYTE*>(lock.pBits),UINT(lock.Pitch));
                    texture->UnlockRect(0);
                }
                if (trace_ && log_ && item.key) log_("materials: texture "+Hex(item.key)+" "+std::to_string(desc.Width)+"x"+std::to_string(desc.Height)+
                    " format="+std::to_string(DWORD(desc.Format))+(files_.count(item.key)?" refined":"")+(unit?" unit":" scene"));
            }
            texture->SetPrivateData(kFingerprint,&item.key,sizeof(item.key),0);
        }
        known=known_.insert_or_assign(base,item).first;
    }
    known->second.lastFrame=frame_;
    result.width=known->second.width; result.height=known->second.height;
    const auto file=known->second.key?files_.find(known->second.key):files_.end();
    if (file==files_.end()) return result;
    auto entry=entries_.find(file->first);
    if (entry==entries_.end()) { Queue(file->first,file->second); return result; }
    entry->second.lastFrame=frame_;
    // Show both halves together. A sharp picture with the old relief flickers.
    if (!entry->second.pending) { result.color=entry->second.color.Get(); result.surface=entry->second.surface.Get(); }
    return result;
}
unsigned Materials::Ready() const {
    return unsigned(std::count_if(entries_.begin(),entries_.end(),[](const auto& e){return !e.second.pending && e.second.bytes;}));
}
}
