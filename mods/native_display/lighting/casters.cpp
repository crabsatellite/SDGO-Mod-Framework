#include "casters.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace native_display {
namespace {
using Query=void(__thiscall*)(void*,void**,int*,int,const float*);
using Construct=void*(__thiscall*)(void*);
using Sort=void(__thiscall*)(void*);
constexpr int kObjects=2048;
constexpr float kReach=5600, kSweep=5000;
constexpr SIZE_T kQueueBytes=0x20008;
Query query;
Construct construct;
Sort sortQueue;
BYTE* queue;
void* found[kObjects];
void* visible[kObjects];
bool failed;

template<class T> T Read(const void* base, SIZE_T offset) { T v; std::memcpy(&v,static_cast<const BYTE*>(base)+offset,sizeof v); return v; }
template<class... A> void Call(void* object, SIZE_T slot, A... arguments) {
    reinterpret_cast<void(__thiscall*)(void*,A...)>(Read<void*>(Read<void*>(object,0),slot))(object,arguments...);
}
// Can anything between the object and the ground below it, along this
// direction, be on screen?
bool Reaches(const float* frustum, const float* centre, float radius, const float* step, float length) {
    for (int p=0;p<6;++p) {
        const float* n=frustum+p*4;
        const float from=n[0]*centre[0]+n[1]*centre[1]+n[2]*centre[2]+n[3];
        const float to=from+(n[0]*step[0]+n[1]*step[1]+n[2]*step[2])*length;
        if (std::max(from,to)<-radius) return false;
    }
    return true;
}
unsigned Walk(BYTE* document, const float* eye, const float* sun, OffscreenCasters::DrawQueue draw) {
    unsigned submitted=0;
    __try {
        auto* tree=Read<void*>(document,0x82C4);
        auto* camera=Read<BYTE*>(document,0x82C8);
        const int shown=Read<int>(document,0x1EB0);
        if (!tree || !camera || shown<=0 || shown>kObjects) return 0;
        std::memcpy(visible,document+0x1EB4,shown*sizeof(void*));
        std::sort(visible,visible+shown);
        float box[24]{};
        for (int k=0;k<3;++k) {
            box[k*8+k]=1; box[k*8+3]=kReach-eye[k];
            box[k*8+4+k]=-1; box[k*8+7]=kReach+eye[k];
        }
        const auto* frustum=reinterpret_cast<const float*>(camera+0x2B0);
        const float fall[]={-sun[0],-sun[1],-sun[2]}, down[]={0,-1,0};
        int count=0;
        query(tree,found,&count,kObjects,box);
        construct(queue);
        for (int i=0;i<count && i<kObjects;++i) {
            auto* object=static_cast<BYTE*>(found[i]);
            if (!object || std::binary_search(visible,visible+shown,found[i])) continue;
            float b[6]; std::memcpy(b,object+0xBC,sizeof b);
            const float centre[]={(b[0]+b[3])*.5f,(b[1]+b[4])*.5f,(b[2]+b[5])*.5f};
            const float x=b[3]-b[0],y=b[4]-b[1],z=b[5]-b[2],radius=.5f*std::sqrt(x*x+y*y+z*z);
            if (!(radius>.5f) || !std::isfinite(radius+centre[0]+centre[1]+centre[2])) continue;
            const float length=std::min(kSweep,std::max(0.f,b[4]-eye[1]+4000.f)/std::max(sun[1],.1f));
            if (!Reaches(frustum,centre,radius,fall,length) && !Reaches(frustum,centre,radius,down,2000)) continue;
            Call(object,0x38,camera);
            Call(object,0x34,queue);
            ++submitted;
            // A unit's carried equipment belongs to its owner object.
            const auto is=reinterpret_cast<bool(__thiscall*)(void*,int)>(Read<void*>(Read<void*>(object,0),0x14));
            if (is(object,2)) if (auto* unit=Read<void*>(object,0xC)) Call(unit,0x20,queue);
        }
        if (Read<int>(queue,0x20004)>0) { sortQueue(queue); draw(queue); }
    } __except(EXCEPTION_EXECUTE_HANDLER) { failed=true; }
    return submitted;
}
}
bool OffscreenCasters::Install(const SdgoApi* api, SdgoMod* mod) {
    query=reinterpret_cast<Query>(api->Symbol(mod,"native_display.visible_query"));
    construct=reinterpret_cast<Construct>(api->Symbol(mod,"native_display.render_queue"));
    sortQueue=reinterpret_cast<Sort>(api->Symbol(mod,"native_display.render_queue_sort"));
    if (!queue) queue=static_cast<BYTE*>(HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,kQueueBytes));
    return query && construct && sortQueue && queue;
}
unsigned OffscreenCasters::Submit(void* document, const D3DMATRIX& v, const float sun[3], DrawQueue draw) {
    if (!document || !draw || failed || !query || !construct || !sortQueue || !queue) return 0;
    float eye[3];
    for (int k=0;k<3;++k) eye[k]=-(v.m[3][0]*v.m[k][0]+v.m[3][1]*v.m[k][1]+v.m[3][2]*v.m[k][2]);
    if (!std::isfinite(eye[0]+eye[1]+eye[2])) return 0;
    return Walk(static_cast<BYTE*>(document),eye,sun,draw);
}
}
