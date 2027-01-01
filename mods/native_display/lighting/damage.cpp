#include "damage.h"
#include <algorithm>
#include <cmath>

namespace sdgo::graphics {
namespace {
Point3 operator-(Point3 a, Point3 b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
Point3 operator+(Point3 a, Point3 b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
Point3 operator*(Point3 a, float s) { return {a.x*s,a.y*s,a.z*s}; }
float Dot(Point3 a, Point3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
Point3 Cross(Point3 a, Point3 b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
float RowScale(const std::array<float,16>& w) { return std::sqrt(w[0]*w[0]+w[1]*w[1]+w[2]*w[2]); }
}
Point3 ToWorld(const std::array<float,16>& w, Point3 p) {
    return {p.x*w[0]+p.y*w[4]+p.z*w[8]+w[12],p.x*w[1]+p.y*w[5]+p.z*w[9]+w[13],p.x*w[2]+p.y*w[6]+p.z*w[10]+w[14]};
}
bool ToLocal(const std::array<float,16>& w, Point3 p, bool point, Point3& out) {
    const Point3 x{w[0],w[1],w[2]},y{w[4],w[5],w[6]},z{w[8],w[9],w[10]};
    const Point3 yz=Cross(y,z),zx=Cross(z,x),xy=Cross(x,y);
    const float det=Dot(x,yz);
    if (!std::isfinite(det) || std::abs(det)<1e-9f) return false;
    if (point) p=p-Point3{w[12],w[13],w[14]};
    out={Dot(p,yz)/det,Dot(p,zx)/det,Dot(p,xy)/det};
    return std::isfinite(out.x) && std::isfinite(out.y) && std::isfinite(out.z);
}
bool HitTriangle(Point3 o, Point3 d, Point3 a, Point3 b, Point3 c, float& distance) {
    const Point3 e=b-a,f=c-a,p=Cross(d,f);
    const float det=Dot(e,p);
    if (std::abs(det)<1e-9f) return false;
    const Point3 t=o-a; const float u=Dot(t,p)/det;
    if (u<0||u>1) return false;
    const Point3 q=Cross(t,e); const float v=Dot(d,q)/det;
    if (v<0||u+v>1) return false;
    const float r=Dot(f,q)/det;
    if (r<=0) return false;
    distance=r; return true;
}
float Heat(WoundKind kind, float age) {
    if (age<0) return 0;
    switch (kind) {
    case WoundKind::Slash: return .72f*std::exp(-age/3.2f)+.28f*std::exp(-age/16.f);
    case WoundKind::Melt: return .70f*std::exp(-age/2.4f)+.24f*std::exp(-age/11.f);
    case WoundKind::Blast: return .42f*std::exp(-age/1.6f)+.10f*std::exp(-age/7.f);
    case WoundKind::Chip: return .34f*std::exp(-age/.6f);
    default: return .10f*std::exp(-age/.35f);
    }
}
float SmokeRate(float wear) { return wear<.55f?0.f:.7f+std::min((wear-.55f)/.35f,1.f)*1.5f; }
float SparkRate(float wear) { return wear<.70f?0.f:.35f+std::min((wear-.70f)/.25f,1.f)*.75f; }
void UnitDamage::Health(int now, int maximum) {
    if (maximum>0 && maximum!=full_) full_=maximum;
    if (now>0 && (health_<=0 || (now>=full_ && health_<full_))) Clear();
    health_=now;
}
float UnitDamage::Wear() const {
    return full_>0?std::clamp(1.f-float(std::max(health_,0))/float(full_),0.f,1.f):0.f;
}
void UnitDamage::Add(const Impact& hit, const std::vector<Part>& parts, float now) {
    const float seed=float((++count_*37)%64)/64.f;
    const Point3 middle=(hit.from+hit.to)*.5f,span=hit.to-hit.from;
    const float reach=std::sqrt(Dot(span,span))*.5f+hit.radius*1.6f;
    for (const auto& part:parts) {
        // Leave parts alone that the blow cannot touch.
        const float scale=RowScale(part.world);
        Point3 centre=ToWorld(part.world,(part.low+part.high)*.5f);
        const Point3 size=part.high-part.low;
        const float bound=std::sqrt(Dot(size,size))*.5f*scale;
        const Point3 away=centre-middle;
        if (!(scale>1e-6f) || Dot(away,away)>(reach+bound)*(reach+bound)) continue;
        Wound w; w.kind=hit.kind; w.seed=seed; w.born=now; w.radius=hit.radius;
        if (!ToLocal(part.world,hit.from,true,w.a) || !ToLocal(part.world,hit.to,true,w.b) || !ToLocal(part.world,hit.direction,false,w.dir)) continue;
        // Wounds are measured in world units along the part's own axes.
        w.a=w.a*scale; w.b=w.b*scale;
        const float length=std::sqrt(Dot(w.dir,w.dir));
        if (!(length>1e-6f)) continue;
        w.dir=w.dir*(1/length);
        auto along=w.b-w.a; along=along-w.dir*Dot(along,w.dir); w.b=w.a+along;
        // Closest approach of the cut to the part's box, seen along the blow.
        const Point3 lo=part.low*scale,hi=part.high*scale;
        float nearest=1e9f;
        for (int i=0;i<=8;++i) {
            const Point3 p=w.a+along*(i/8.f);
            const Point3 q{std::clamp(p.x,lo.x,hi.x),std::clamp(p.y,lo.y,hi.y),std::clamp(p.z,lo.z,hi.z)};
            nearest=std::min(nearest,Dot(p-q,p-q));
        }
        if (nearest>std::max(reach*.5f,hit.radius*1.6f)*std::max(reach*.5f,hit.radius*1.6f)) continue;
        auto& list=parts_[part.node];
        if (list.size()>=PartDamage::kWounds) {
            // Light marks give way first, then the oldest.
            auto victim=std::min_element(list.begin(),list.end(),[](const Wound& a,const Wound& b) {
                const auto rank=[](WoundKind k){return k==WoundKind::Scuff?0:k==WoundKind::Chip?1:2;};
                return rank(a.kind)!=rank(b.kind)?rank(a.kind)<rank(b.kind):a.born<b.born;
            });
            const auto rank=[](WoundKind k){return k==WoundKind::Scuff?0:k==WoundKind::Chip?1:2;};
            if (rank(victim->kind)>rank(w.kind)) continue;
            list.erase(victim);
        }
        list.push_back(w);
    }
}
void UnitDamage::Describe(std::uint32_t node, float now, PartDamage& out) const {
    out={};
    const float wear=Wear();
    out.state[1]=wear; out.state[2]=1; out.state[3]=float(node%17)/17.f;
    const auto it=parts_.find(node);
    if (it==parts_.end()) return;
    unsigned n=0;
    for (const auto& w:it->second) {
        if (n>=PartDamage::kWounds) break;
        // Old cuts smoulder again when the unit is about to fall.
        const float ember=w.kind<=WoundKind::Melt?std::clamp((wear-.80f)*5.f,0.f,1.f)*.20f:0.f;
        float (*c)[4]=out.wounds+n*3;
        c[0][0]=w.a.x;c[0][1]=w.a.y;c[0][2]=w.a.z;c[0][3]=w.radius;
        c[1][0]=w.b.x;c[1][1]=w.b.y;c[1][2]=w.b.z;c[1][3]=float(unsigned(w.kind))+w.seed*.9f;
        c[2][0]=w.dir.x;c[2][1]=w.dir.y;c[2][2]=w.dir.z;c[2][3]=std::max(Heat(w.kind,now-w.born),ember);
        ++n;
    }
    out.state[0]=float(n);
}
bool UnitDamage::Open(unsigned pick, const std::vector<Part>& parts, float now, Leak& out) const {
    // Deep wounds first. A unit worn down by rapid fire alone leaks from the
    // bullet holes. Scuffs from a successful guard never open the armour.
    bool deep=false;
    for (const auto& part:parts) if (const auto it=parts_.find(part.node);it!=parts_.end())
        for (const auto& w:it->second) deep=deep || w.kind<=WoundKind::Melt || w.kind==WoundKind::Blast;
    unsigned total=0;
    for (int pass=0;pass<2;++pass) {
        for (const auto& part:parts) {
            const auto it=parts_.find(part.node);
            if (it==parts_.end()) continue;
            for (const auto& w:it->second) {
                if (w.kind==WoundKind::Scuff || (deep && w.kind==WoundKind::Chip)) continue;
                if (!pass) { ++total; continue; }
                if (pick--) continue;
                const float scale=RowScale(part.world);
                if (!(scale>1e-6f)) return false;
                out.at=ToWorld(part.world,(w.a+w.b)*(.5f/scale));
                const Point3 zero=ToWorld(part.world,{}),in=ToWorld(part.world,w.dir)-zero;
                const float length=std::sqrt(Dot(in,in));
                out.away=length>1e-6f?in*(-1/length):Point3{0,1,0};
                out.age=now-w.born; out.kind=w.kind;
                return true;
            }
        }
        if (!total) return false;
        pick%=total;
    }
    return false;
}
}
