#include "rubble.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <random>

namespace sdgo::graphics {
namespace {
constexpr float kGravity=340.f;       // world units per second squared
constexpr float kStay=9.f, kLeave=3.f;
constexpr unsigned kMostTriangles=60000;

Point3 operator+(Point3 a,Point3 b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
Point3 operator-(Point3 a,Point3 b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
Point3 operator*(Point3 a,float s) { return {a.x*s,a.y*s,a.z*s}; }
float Dot(Point3 a,Point3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
Point3 Cross(Point3 a,Point3 b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
float Length(Point3 a) { return std::sqrt(Dot(a,a)); }
Point3 Unit(Point3 a,Point3 fallback={0,1,0}) { const float l=Length(a); return l>1e-5f?a*(1/l):fallback; }
bool Finite(Point3 a) { return std::isfinite(a.x+a.y+a.z); }
RubbleVertex Mix(const RubbleVertex& a,const RubbleVertex& b,float t) {
    return {a.p+(b.p-a.p)*t,Unit(a.n+(b.n-a.n)*t,a.n),a.u+(b.u-a.u)*t,a.v+(b.v-a.v)*t};
}
struct Box {
    Point3 low{1e30f,1e30f,1e30f}, high{-1e30f,-1e30f,-1e30f};
    void Add(Point3 p) {
        low={std::min(low.x,p.x),std::min(low.y,p.y),std::min(low.z,p.z)};
        high={std::max(high.x,p.x),std::max(high.y,p.y),std::max(high.z,p.z)};
    }
};
// An edge a cut has opened. The broken face is built on it.
struct Edge { RubbleVertex a,b; Point3 face; };
struct Piece {
    std::vector<std::vector<RubbleVertex>> walls;
    std::vector<std::vector<Edge>> edges;
    Box box;
    float size{};
    explicit Piece(std::size_t surfaces):walls(surfaces),edges(surfaces) {}
    void Measure() {
        box={}; bool any=false;
        for (const auto& w:walls) for (const auto& v:w) { box.Add(v.p); any=true; }
        size=any?Length(box.high-box.low):0;
    }
};
void Split(const Piece& from,Point3 normal,float distance,Piece& front,Piece& back) {
    for (std::size_t s=0;s<from.walls.size();++s) {
        const auto& wall=from.walls[s];
        for (std::size_t t=0;t+2<wall.size();t+=3) {
            float d[3]; int inside=0;
            for (int k=0;k<3;++k) { d[k]=Dot(wall[t+k].p,normal)-distance; inside+=d[k]>=0; }
            if (inside==3 || !inside) {
                auto& into=(inside?front:back).walls[s];
                into.insert(into.end(),wall.begin()+t,wall.begin()+t+3);
                continue;
            }
            RubbleVertex cut[2]; int cuts=0;
            RubbleVertex side[2][4]; int count[2]{};
            for (int k=0;k<3;++k) {
                const int n=(k+1)%3; const auto& a=wall[t+k]; const auto& b=wall[t+n];
                const int half=d[k]>=0?0:1;
                side[half][count[half]++]=a;
                if ((d[k]>=0)!=(d[n]>=0)) {
                    const auto c=Mix(a,b,d[k]/(d[k]-d[n]));
                    side[0][count[0]++]=c; side[1][count[1]++]=c;
                    if (cuts<2) cut[cuts++]=c;
                }
            }
            for (int half=0;half<2;++half) {
                auto& piece=half?back:front; auto& into=piece.walls[s];
                for (int k=2;k<count[half];++k) { into.push_back(side[half][0]); into.push_back(side[half][k-1]); into.push_back(side[half][k]); }
                if (cuts==2) piece.edges[s].push_back({cut[0],cut[1],half?normal:normal*-1.f});
            }
        }
        for (const auto& e:from.edges[s]) {
            const float a=Dot(e.a.p,normal)-distance,b=Dot(e.b.p,normal)-distance;
            if ((a>=0)==(b>=0)) { (a>=0?front:back).edges[s].push_back(e); continue; }
            const auto c=Mix(e.a,e.b,a/(a-b));
            (a>=0?front:back).edges[s].push_back({e.a,c,e.face});
            (a>=0?back:front).edges[s].push_back({c,e.b,e.face});
        }
    }
    front.Measure(); back.Measure();
}
void Multiply(const float a[4],const float b[4],float out[4]) {
    const float r[4]={a[3]*b[0]+a[0]*b[3]+a[1]*b[2]-a[2]*b[1],a[3]*b[1]-a[0]*b[2]+a[1]*b[3]+a[2]*b[0],
                      a[3]*b[2]+a[0]*b[1]-a[1]*b[0]+a[2]*b[3],a[3]*b[3]-a[0]*b[0]-a[1]*b[1]-a[2]*b[2]};
    const float l=std::sqrt(r[0]*r[0]+r[1]*r[1]+r[2]*r[2]+r[3]*r[3]);
    for (int i=0;i<4;++i) out[i]=r[i]/std::max(l,1e-6f);
}
void Rotate(float q[4],Point3 turn) {
    const float angle=Length(turn); if (angle<1e-6f) return;
    const float s=std::sin(angle*.5f)/angle; const float step[4]={turn.x*s,turn.y*s,turn.z*s,std::cos(angle*.5f)};
    Multiply(step,q,q);
}
// World directions of the three chunk axes.
void Axes(const float q[4],Point3 out[3]) {
    const float x=q[0],y=q[1],z=q[2],w=q[3];
    out[0]={1-2*(y*y+z*z),2*(x*y+z*w),2*(x*z-y*w)};
    out[1]={2*(x*y-z*w),1-2*(x*x+z*z),2*(y*z+x*w)};
    out[2]={2*(x*z+y*w),2*(y*z-x*w),1-2*(x*x+y*y)};
}
float Reach(const Point3 axes[3],Point3 half) {
    return std::abs(axes[0].y)*half.x+std::abs(axes[1].y)*half.y+std::abs(axes[2].y)*half.z;
}
}

bool Rubble::Break(const std::vector<RubbleSurface>& surfaces,const RubbleSettings& settings,Ground ground) {
    *this={}; settings_=settings; ground_=std::move(ground);
    std::minstd_rand random(settings.seed%2147483646u+1);
    const auto between=[&](float a,float b) { return a+(b-a)*float(random()-random.min())/float(random.max()-random.min()); };
    std::size_t total=0;
    Piece whole(surfaces.size());
    for (std::size_t s=0;s<surfaces.size();++s) {
        const auto& in=surfaces[s].triangles; total+=in.size()/3;
        if (in.size()%3 || total>kMostTriangles) return false;
        for (const auto& v:in) if (!Finite(v.p) || !Finite(v.n) || !std::isfinite(v.u+v.v)) return false;
        whole.walls[s]=in;
    }
    whole.Measure();
    if (whole.size<20) return false;
    low_=whole.box.low; high_=whole.box.high; deck_=low_.y;
    const Point3 extent=high_-low_;
    const float finest=std::clamp(whole.size*.16f,24.f,320.f);
    std::vector<Piece> pieces; pieces.push_back(std::move(whole));
    for (unsigned attempt=0;attempt<settings.most*3 && pieces.size()<settings.most;++attempt) {
        auto largest=std::max_element(pieces.begin(),pieces.end(),[](const Piece& a,const Piece& b) { return a.size<b.size; });
        if (largest->size<finest) break;
        const Point3 span=largest->box.high-largest->box.low, middle=(largest->box.low+largest->box.high)*.5f;
        Point3 normal=span.x>=span.y&&span.x>=span.z?Point3{1,0,0}:span.y>=span.z?Point3{0,1,0}:Point3{0,0,1};
        normal=Unit(normal+Point3{between(-.3f,.3f),between(-.3f,.3f),between(-.3f,.3f)});
        const Point3 through=middle+Point3{span.x*between(-.14f,.14f),span.y*between(-.14f,.14f),span.z*between(-.14f,.14f)};
        Piece front(surfaces.size()),back(surfaces.size());
        Split(*largest,normal,Dot(through,normal),front,back);
        if (front.size<=0 || back.size<=0) { largest->size*=.5f; continue; }
        *largest=std::move(front); pieces.push_back(std::move(back));
    }
    // Walls get a thickness, so a slab shows its broken side and its back.
    const float thick=std::clamp(Length(extent)*.018f,3.f,16.f);
    for (auto& piece:pieces) {
        RubbleChunk chunk;
        piece.Measure();
        chunk.home=(piece.box.low+piece.box.high)*.5f; chunk.at=chunk.home;
        chunk.half=(piece.box.high-piece.box.low)*.5f;
        for (std::size_t s=0;s<piece.walls.size();++s) {
            const unsigned start=unsigned(vertices_.size());
            const auto put=[&](RubbleVertex v) { v.p=v.p-chunk.home; vertices_.push_back(v); };
            const auto behind=[&](RubbleVertex v,Point3 n) { v.p=v.p-v.n*thick; v.n=n; return v; };
            for (std::size_t t=0;t+2<piece.walls[s].size();t+=3) {
                const auto* v=&piece.walls[s][t];
                for (int k=0;k<3;++k) put(v[k]);
                for (int k=2;k>=0;--k) put(behind(v[k],v[k].n*-1.f));
            }
            for (const auto& e:piece.edges[s]) {
                auto a=e.a,b=e.b; const auto c=behind(a,e.face),d=behind(b,e.face);
                a.n=b.n=e.face;
                put(a); put(b); put(c); put(b); put(d); put(c);
            }
            if (vertices_.size()>start) chunk.parts.push_back({unsigned(s),start,unsigned(vertices_.size())-start});
        }
        if (!chunk.parts.empty()) chunks_.push_back(std::move(chunk));
    }
    if (chunks_.size()<2) return false;

    // Start low and next to the blow; everything above follows its support.
    std::vector<std::size_t> order(chunks_.size());
    for (std::size_t i=0;i<order.size();++i) order[i]=i;
    std::sort(order.begin(),order.end(),[&](std::size_t a,std::size_t b) { return chunks_[a].home.y-chunks_[a].half.y<chunks_[b].home.y-chunks_[b].half.y; });
    const Point3 push=Unit({settings.push.x,0,settings.push.z},{0,0,0});
    const Point3 middle=(low_+high_)*.5f;
    const float size=Length(extent);
    for (std::size_t n=0;n<order.size();++n) {
        auto& c=chunks_[order[n]];
        const float away=Length(c.home-settings.hit)/std::max(size,1.f);
        float last=-1,sum=0; int supports=0;
        for (std::size_t m=0;m<n;++m) {
            const auto& o=chunks_[order[m]];
            if (o.home.y>=c.home.y || std::abs(o.home.x-c.home.x)>(o.half.x+c.half.x)*.9f || std::abs(o.home.z-c.home.z)>(o.half.z+c.half.z)*.9f) continue;
            if (c.home.y-c.half.y>o.home.y+o.half.y+size*.05f) continue;
            last=std::max(last,o.release); sum+=o.release; ++supports;
        }
        c.release=supports?(last*.6f+sum/supports*.4f)+between(.05f,.14f):away*.55f+between(0,.08f);
        // What the blow hits directly breaks away at once.
        if (away<.16f) c.release=std::min(c.release,between(0,.06f));
        const Point3 outward=Unit({c.home.x-middle.x,0,c.home.z-middle.z},{0,0,0});
        const float blow=std::max(0.f,1-away*1.6f),height=(c.home.y-low_.y)/std::max(extent.y,1.f);
        const float pace=std::clamp(size*.16f,18.f,110.f);
        c.velocity=outward*(pace*between(.25f,.85f))+push*(pace*(blow*2.1f+height*.45f));
        c.velocity.y=blow*pace*between(.1f,.7f);
        const Point3 tip=Cross({0,1,0},Unit(c.velocity,{1,0,0}));
        c.spin=tip*between(.25f,1.25f)+Point3{between(-.35f,.35f),between(-.35f,.35f),between(-.35f,.35f)};
        if (settings.weightless) { c.release=away*.25f; c.velocity=Unit(c.home-settings.hit)*(pace*between(.3f,.9f)); }
    }
    // Later slabs come to rest on the earlier ones.
    pile_.cell=std::max(size/14,8.f); pile_.low={low_.x-size*.5f,0,low_.z-size*.5f};
    pile_.across=int((extent.x+size)/pile_.cell)+1; pile_.deep=int((extent.z+size)/pile_.cell)+1;
    pile_.height.assign(std::size_t(pile_.across)*pile_.deep,0);
    for (int i=0;i<6;++i) {
        const float a=i*1.0471976f+between(-.3f,.3f);
        puffs_.push_back({{middle.x+std::cos(a)*extent.x*.5f,low_.y+size*.03f,middle.z+std::sin(a)*extent.z*.5f},size*.16f});
    }
    puffs_.push_back({settings.hit,size*.14f});
    return true;
}

float Rubble::Floor(float x,float z) const {
    float base=ground_?ground_(x,z):deck_;
    // A building on a deck or a bridge falls onto that, not through it.
    if (x>low_.x-10 && x<high_.x+10 && z>low_.z-10 && z<high_.z+10) base=std::max(base,deck_);
    const int i=int((x-pile_.low.x)/pile_.cell),j=int((z-pile_.low.z)/pile_.cell);
    if (i>=0 && j>=0 && i<pile_.across && j<pile_.deep) base+=pile_.height[std::size_t(j)*pile_.across+i];
    return base;
}
bool Rubble::Lose(const Rubble& below) {
    if (settings_.weightless || chunks_.empty() || !(below.deck_<deck_-1)) return false;
    const auto size=high_-low_;
    if (below.low_.y>=low_.y-1 || below.high_.y<low_.y-std::max(20.f,size.y*.05f)) return false;
    const float across=std::min(high_.x,below.high_.x)-std::max(low_.x,below.low_.x),deep=std::min(high_.z,below.high_.z)-std::max(low_.z,below.low_.z);
    if (across<=0 || deep<=0 || across*deep<size.x*size.z*.5f) return false;
    deck_=below.deck_;
    std::fill(pile_.height.begin(),pile_.height.end(),0.f);
    for (auto& c:chunks_) if (c.sink<=0) c.resting=c.landed=false;
    return true;
}
void Rubble::Heap(const RubbleChunk& c) {
    Point3 axes[3]; Axes(c.turn,axes);
    const float thickness=std::min(Reach(axes,c.half)*.7f,(high_.y-low_.y)*.07f);
    const float rx=(std::abs(axes[0].x)*c.half.x+std::abs(axes[1].x)*c.half.y+std::abs(axes[2].x)*c.half.z)*.7f;
    const float rz=(std::abs(axes[0].z)*c.half.x+std::abs(axes[1].z)*c.half.y+std::abs(axes[2].z)*c.half.z)*.7f;
    for (int j=int((c.at.z-rz-pile_.low.z)/pile_.cell);j<=int((c.at.z+rz-pile_.low.z)/pile_.cell);++j)
        for (int i=int((c.at.x-rx-pile_.low.x)/pile_.cell);i<=int((c.at.x+rx-pile_.low.x)/pile_.cell);++i)
            if (i>=0 && j>=0 && i<pile_.across && j<pile_.deep) {
                // Slabs crush into each other; a heap stays far below the building.
                auto& height=pile_.height[std::size_t(j)*pile_.across+i];
                height=std::min(height+thickness,(high_.y-low_.y)*.15f);
            }
}

bool Rubble::Step(float seconds) {
    seconds=std::clamp(seconds,0.f,.1f);
    bool any=false;
    for (float left=seconds;left>1e-5f;) {
        const float dt=std::min(left,1/90.f); left-=dt; age_+=dt;
        for (auto& c:chunks_) {
            if (c.gone) continue;
            if (age_<c.release || c.resting) continue;
            if (settings_.weightless) {
                c.at=c.at+c.velocity*dt; Rotate(c.turn,c.spin*dt); continue;
            }
            c.velocity.y-=kGravity*dt;
            c.at=c.at+c.velocity*dt;
            Rotate(c.turn,c.spin*dt);
            Point3 axes[3]; Axes(c.turn,axes);
            // Broken slabs are never full boxes; let them settle a little in.
            const float reach=Reach(axes,c.half)*.86f,depth=Floor(c.at.x,c.at.z)+reach-c.at.y;
            if (depth<=0) continue;
            const float impact=-c.velocity.y;
            c.at.y+=std::min(depth,std::max(impact,60.f)*dt*1.5f);
            if (!c.landed) {
                c.landed=true;
                if (impact>90) puffs_.push_back({{c.at.x,c.at.y-reach,c.at.z},std::clamp(Length(c.half)*.75f,10.f,160.f)});
            }
            c.velocity.y=impact>150?impact*.10f:0;
            const float drag=std::exp(-5.5f*dt);
            c.velocity.x*=drag; c.velocity.z*=drag;
            // Tip over onto the nearest flat side.
            int flat=0; for (int k=1;k<3;++k) if (std::abs(axes[k].y)>std::abs(axes[flat].y)) flat=k;
            const Point3 up=axes[flat].y<0?axes[flat]*-1.f:axes[flat];
            const Point3 level=Cross(up,{0,1,0});
            c.spin=c.spin*std::exp(-7.f*dt)+level*(22.f*dt);
            if (Length(level)<.12f && Length(c.velocity)<14 && Length(c.spin)<.35f) { c.resting=true; Heap(c); }
        }
    }
    for (auto& c:chunks_) {
        if (c.gone) continue;
        const float leaving=(age_-kStay-c.release)/kLeave;
        if (leaving>0) {
            c.resting=!settings_.weightless;
            if (settings_.weightless) c.scale=std::max(0.f,1-leaving);
            else c.sink=leaving*leaving*(Length(c.half)*2+20);
            if (leaving>=1) { c.gone=true; continue; }
        }
        if (!Finite(c.at) || c.at.y<low_.y-6000) { c.gone=true; continue; }
        any=true;
    }
    return any;
}

void Rubble::Reveal(Point3 eye,Point3 player,float seconds) {
    const auto line=player-eye; const float length=std::max(Dot(line,line),1e-3f);
    for (auto& c:chunks_) {
        const Point3 middle{c.at.x,c.at.y-c.sink,c.at.z};
        const auto nearest=eye+line*std::clamp(Dot(middle-eye,line)/length,0.f,1.f);
        const bool blocks=Length(middle-nearest)<Length(c.half)*.85f+12;
        c.veil=std::clamp(c.veil+(blocks?seconds:-seconds)*6,0.f,1.f);
    }
}
void Rubble::Place(const RubbleChunk& c,float m[16]) const {
    Point3 axes[3]; Axes(c.turn,axes);
    for (int k=0;k<3;++k) { m[k*4]=axes[k].x*c.scale; m[k*4+1]=axes[k].y*c.scale; m[k*4+2]=axes[k].z*c.scale; m[k*4+3]=0; }
    m[12]=c.at.x; m[13]=c.at.y-c.sink; m[14]=c.at.z; m[15]=1;
}
}
