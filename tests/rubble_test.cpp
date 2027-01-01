#include "../mods/native_display/lighting/rubble.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace sdgo::graphics;
static int failures;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n",__LINE__,#x); ++failures; } } while (0)

// A plain box building, two triangles per wall, as low-poly maps have them.
static RubbleSurface Box(Point3 low,Point3 high) {
    RubbleSurface out;
    const Point3 c[8]={{low.x,low.y,low.z},{high.x,low.y,low.z},{high.x,high.y,low.z},{low.x,high.y,low.z},
                       {low.x,low.y,high.z},{high.x,low.y,high.z},{high.x,high.y,high.z},{low.x,high.y,high.z}};
    const int f[6][4]={{0,1,2,3},{5,4,7,6},{4,0,3,7},{1,5,6,2},{3,2,6,7},{4,5,1,0}};
    const Point3 n[6]={{0,0,-1},{0,0,1},{-1,0,0},{1,0,0},{0,1,0},{0,-1,0}};
    for (int k=0;k<6;++k) for (int i:{0,1,2,0,2,3}) out.triangles.push_back({c[f[k][i]],n[k],float(i==1||i==2),float(i>1)});
    return out;
}
static float Area(const RubbleVertex* v,unsigned count,Point3 facing) {
    float sum=0;
    for (unsigned i=0;i+2<count;i+=3) {
        const Point3 a{v[i+1].p.x-v[i].p.x,v[i+1].p.y-v[i].p.y,v[i+1].p.z-v[i].p.z},b{v[i+2].p.x-v[i].p.x,v[i+2].p.y-v[i].p.y,v[i+2].p.z-v[i].p.z};
        if (v[i].n.x*facing.x+v[i].n.y*facing.y+v[i].n.z*facing.z<.999f) continue;
        const Point3 c{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
        sum+=.5f*std::sqrt(c.x*c.x+c.y*c.y+c.z*c.z);
    }
    return sum;
}
int main() {
    const Point3 low{-150,0,-120},high{150,500,120};
    const std::vector<RubbleSurface> walls{Box(low,high)};
    RubbleSettings settings; settings.seed=77; settings.hit={150,60,0}; settings.push={-1,0,0};
    Rubble rubble;
    CHECK(rubble.Break(walls,settings,[](float,float) { return 0.f; }));
    const auto& chunks=rubble.Chunks();
    CHECK(chunks.size()>=12 && chunks.size()<=settings.most);
    // Nothing of the facade is lost or added while it is cut.
    CHECK(std::abs(Area(rubble.Vertices().data(),unsigned(rubble.Vertices().size()),{1,0,0})-240*500)<240*500*1.02f);
    for (const auto& c:chunks) for (const auto& p:c.parts) CHECK(p.count%3==0 && p.start+p.count<=rubble.Vertices().size());
    // The top cannot leave before something below it does.
    const auto top=std::max_element(chunks.begin(),chunks.end(),[](auto& a,auto& b) { return a.home.y<b.home.y; });
    const auto bottom=std::min_element(chunks.begin(),chunks.end(),[](auto& a,auto& b) { return a.release<b.release; });
    CHECK(top->release>bottom->release+.1f);
    CHECK(!rubble.TakePuffs().empty());
    float whole[16]; rubble.Place(chunks[0],whole);
    CHECK(whole[0]==1 && whole[12]==chunks[0].home.x && whole[13]==chunks[0].home.y);

    unsigned steps=0; bool alive=true; float highest=0,deepest=1e9f;
    for (;alive && steps<60*6;++steps) alive=rubble.Step(1/60.f);
    CHECK(alive);
    unsigned resting=0;
    for (const auto& c:chunks) {
        resting+=c.resting;
        float m[16]; rubble.Place(c,m);
        for (const auto& p:c.parts) for (unsigned i=0;i<p.count;++i) {
            const auto& v=rubble.Vertices()[p.start+i].p;
            const float y=v.x*m[1]+v.y*m[5]+v.z*m[9]+m[13];
            CHECK(std::isfinite(y)); highest=std::max(highest,y); deepest=std::min(deepest,y);
        }
    }
    std::printf("chunks=%u resting=%u highest=%.0f deepest=%.0f\n",unsigned(chunks.size()),resting,highest,deepest);
    CHECK(resting>=chunks.size()*3/4);
    CHECK(highest<330 && deepest>-90);
    CHECK(!rubble.TakePuffs().empty());
    for (;alive && steps<60*30;++steps) alive=rubble.Step(1/60.f);
    CHECK(!alive);

    // Every player sees the same collapse.
    Rubble again; CHECK(again.Break(walls,settings,{}));
    Rubble twin; CHECK(twin.Break(walls,settings,{}));
    for (int i=0;i<120;++i) { again.Step(1/60.f); twin.Step(1/60.f); }
    for (std::size_t i=0;i<again.Chunks().size();++i) CHECK(again.Chunks()[i].at.y==twin.Chunks()[i].at.y);
    // A deck in the air holds the debris that lands on it.
    Rubble deck; CHECK(deck.Break({Box({-150,800,-120},{150,1100,120})},settings,[](float,float) { return 0.f; }));
    for (int i=0;i<300;++i) deck.Step(1/60.f);
    CHECK(std::count_if(deck.Chunks().begin(),deck.Chunks().end(),[](auto& c) { return c.at.y>780; })>int(deck.Chunks().size()/2));
    // In space there is no ground and nothing falls.
    settings.weightless=true; Rubble drift; CHECK(drift.Break(walls,settings,{}));
    for (int i=0;i<240;++i) drift.Step(1/60.f);
    float mean=0; for (const auto& c:drift.Chunks()) mean+=c.at.y-c.home.y;
    CHECK(mean/drift.Chunks().size()>-5);
    alive=true; for (int i=0;i<60*20 && alive;++i) alive=drift.Step(1/60.f);
    CHECK(!alive);
    // Debris between the camera and the player clears the view, then returns.
    Rubble close; settings.weightless=false; CHECK(close.Break(walls,settings,{}));
    const auto block=close.Chunks()[0].at; const Point3 eye{block.x,block.y,block.z-600},player{block.x,block.y,block.z+600},aside{block.x+9000,block.y,block.z};
    for (int i=0;i<30;++i) close.Reveal(eye,player,1/60.f);
    CHECK(close.Chunks()[0].veil==1);
    for (int i=0;i<30;++i) close.Reveal(aside,{aside.x,aside.y,aside.z+300},1/60.f);
    CHECK(std::all_of(close.Chunks().begin(),close.Chunks().end(),[](auto& c) { return c.veil==0; }));
    // Broken input is refused.
    Rubble none; auto bad=walls; bad[0].triangles[3].p.x=NAN;
    CHECK(!none.Break(bad,settings,{})); CHECK(!none.Break({},settings,{}));
    CHECK(!none.Break({Box({0,0,0},{2,2,2})},settings,{}));
    // A tower of three: whatever order they break in, nothing stays in the air.
    for (const bool upward:{true,false}) {
        Rubble storeys[3]; bool broken[3]{};
        const auto fall=[&](int k) {
            RubbleSettings one; one.seed=5+k; one.hit={130,k*200.f+50,0}; one.push={-1,0,0};
            CHECK(storeys[k].Break({Box({-130,k*200.f,-130},{130,k*200.f+200,130})},one,[](float,float) { return 0.f; })); broken[k]=true;
            for (bool again=true;again;) { again=false; for (int a=0;a<3;++a) for (int b=0;b<3;++b) if (a!=b && broken[a] && broken[b] && storeys[a].Lose(storeys[b])) again=true; }
        };
        const auto highest=[&](int k) { float y=-1e9f; for (const auto& c:storeys[k].Chunks()) y=std::max(y,c.at.y); return y; };
        fall(upward?0:2);
        if (!upward) { for (int i=0;i<200;++i) storeys[2].Step(1/60.f); CHECK(highest(2)>400); }   // on the roof below
        fall(1); fall(upward?2:0);
        for (int i=0;i<240;++i) for (auto& s:storeys) s.Step(1/60.f);
        for (int k=0;k<3;++k) CHECK(highest(k)<140);
    }
    // A neighbour does not take a building's floor away.
    {
        Rubble deck,side; RubbleSettings one; one.hit={0,210,0}; one.push={1,0,0};
        CHECK(deck.Break({Box({-100,200,-100},{100,400,100})},one,[](float,float) { return 0.f; }));
        CHECK(side.Break({Box({90,0,-100},{300,300,100})},one,[](float,float) { return 0.f; }));
        CHECK(!deck.Lose(side) && !side.Lose(deck));
    }
    if (!failures) std::puts("rubble ok");
    return failures!=0;
}
