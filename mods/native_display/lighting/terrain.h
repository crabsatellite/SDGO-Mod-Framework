#pragma once
#include "world.h"
#include "environment.h"
#include <fstream>
#include <array>
#include <limits>
#include <cmath>
#include <cstring>

namespace sdgo::graphics {
struct TerrainKey {
    UINT width{}, height{};
    float dx{}, dz{}, heights[16]{};
    const float* grid{};
    DWORD flags{};
};
struct TerrainLighting {
    TerrainKey key{};
    Profile profile{};
    DWORD fog{}, diffuse{};
    UINT weather{};
    bool hasGround{};
    float sun[3]{};
    std::vector<Water> water;
    std::vector<SceneLight> lamps;
};

class TerrainIndex {
    std::vector<TerrainLighting> records;
    template<class T> static bool Read(std::ifstream& in, T& v) {
        return bool(in.read(reinterpret_cast<char*>(&v),sizeof(v)));
    }
public:
    size_t Size() const { return records.size(); }
    bool Load(const std::filesystem::path& file) {
        records.clear();
        std::ifstream in(file,std::ios::binary);
        char magic[8]; UINT size;
        if (!in || !Read(in,magic) || (std::memcmp(magic,"SDGOENV5",8) && std::memcmp(magic,"SDGOENV6",8)) ||
            !Read(in,size) || size>1024) return false;
        std::vector<TerrainLighting> result(size);
        static_assert(sizeof(SceneLight)==32 && sizeof(Water)==28);
        size_t budget=16u<<20;
        for(auto& m:result) {
            UINT count,planes;
            if (!Read(in,m.key.width) || !Read(in,m.key.height) || !Read(in,m.fog) ||
                !Read(in,m.diffuse) || !Read(in,m.key.flags) || !Read(in,m.weather) || !Read(in,count) || !Read(in,planes) ||
                !Read(in,m.key.dx) || !Read(in,m.key.dz) || !Read(in,m.sun) || !Read(in,m.key.heights) ||
                count>1024 || planes>512 || m.key.width>4096 || m.key.height>4096) return false;
            m.hasGround=(m.weather & 0x100u)!=0; m.weather &= 255;
            const size_t bytes=count*sizeof(SceneLight)+planes*sizeof(Water);
            if (bytes>budget) return false;
            budget-=bytes;
            m.lamps.resize(count); m.water.resize(planes);
            for(auto& l:m.lamps) {
                if(!Read(in,l) || !(l.radius>0 && l.radius<=1e6f) || !std::isfinite(l.strength)) return false;
                for(int i=0;i<3;++i) if(!std::isfinite(l.xyz[i])||!std::isfinite(l.rgb[i])) return false;
            }
            for(auto& q:m.water) {
                if(!Read(in,q) || !std::isfinite(q.x+q.z+q.level+q.dirX+q.dirZ+q.extentX+q.extentZ) ||
                    q.extentX<=0 || q.extentZ<=0) return false;
            }
            if(magic[7]=='6' && (!Read(in,m.profile) || !m.profile.Valid()))return false;
        }
        if (in.peek()!=EOF) return false;
        records.swap(result);
        return true;
    }
    const TerrainLighting* Find(const TerrainKey& k,DWORD fog,const D3DLIGHT9& source) const {
        const auto& light=source.Direction;
        const TerrainLighting* best=nullptr;
        bool tie=false;
        float score=std::numeric_limits<float>::max();
        for(const auto& e:records) {
            if ((fog&0xffffff)!=(e.fog&0xffffff) || k.width!=e.key.width || k.height!=e.key.height ||
                !(std::abs(k.dx-e.key.dx)<.01f && std::abs(k.dz-e.key.dz)<.01f)) continue;
            const float a=e.sun[0]*light.x+e.sun[1]*light.y+e.sun[2]*light.z;
            const float len=std::sqrt(e.sun[0]*e.sun[0]+e.sun[1]*e.sun[1]+e.sun[2]*e.sun[2]);
            if (!(len>.001f && a/len<-.998f)) continue;
            int equal=0;
            for(int i=0;i<16;++i) if(std::abs(k.heights[i]-e.key.heights[i])<.05f) ++equal;
            if (equal!=16) continue;
            auto sq=[](float v){return v*v;};
            const float cost=sq((e.diffuse>>16&255)-255.f*source.Diffuse.r)+
                sq((e.diffuse>>8&255)-255.f*source.Diffuse.g)+sq((e.diffuse&255)-255.f*source.Diffuse.b)
                +(e.key.flags==k.flags?0.f:1e4f);
            if (cost<score-.0001f) {best=&e;score=cost;tie=false;continue;}
            if (cost>score+.0001f)continue;
            if (best) {
                // Ambiguous terrain never borrows another arena's lamps or water.
                if (e.hasGround!=best->hasGround || e.weather!=best->weather || e.lamps.size()!=best->lamps.size() || e.water.size()!=best->water.size() ||
                    (!e.lamps.empty() && std::memcmp(e.lamps.data(),best->lamps.data(),sizeof(SceneLight)*e.lamps.size())) ||
                    (!e.water.empty() && std::memcmp(e.water.data(),best->water.data(),sizeof(Water)*e.water.size()))) tie=true;
            } else best=&e;
        }
        return tie ? nullptr : best;
    }
};
}
