#include "sdgo/experience.h"
#include <cstdlib>
#include <tuple>
using namespace sdgo::oc_custom::xp;

int main() {
    Stock s{};
    s.uid = 42;
    s.level = 1;
    s.gb = 5000;
    s.costs = {300,500,800,1200,1600,2000,2800,4700,9500,19000,38000,57000};
    s.full = {6,37,0,0};
    s.empty = {4,1,1,1};
    if (Need(s,2)!=300 || Need(s,cap)!=80400 || Plan(s,cap)!=Counts{}) return 1;
    Stock a = s;
    if (Preview(a,Action::fill,{1,1,0,1})!=Result::funds || a.gb!=5000 || a.full!=s.full) return 2;
    if (Preview(a,Action::fill,{2,1,0,0})!=Result::ok || a.gb!=3600 ||
        a.full!=Counts{8,38,0,0} || a.empty!=Counts{2,0,1,1} || a.exp) return 3;
    if (Preview(a,Action::apply,{4,4,0,0})!=Result::ok || a.level!=6 || a.exp!=400 || a.gb!=3600) return 4;
    a.level = 11;
    a.exp = 3296;
    if (Preview(a,Action::apply,{0,35,0,0})!=Result::inventory ||
        Preview(a,Action::apply,{4,34,0,0})!=Result::ok || a.level!=12 || a.exp!=96) return 5;
    if (Preview(a,Action::apply,{0,0,0,0})!=Result::inventory) return 6;
    a.full = {8,38,0,0};
    if (Preview(a,Action::apply,{1,0,0,0})!=Result::level) return 7;
    a.level=11; a.exp=3296;
    if (Preview(a,Action::apply,{0,36,0,0})!=Result::excess ||
        Plan(a,12)!=Counts{4,34,0,0}) return 8;
    a.rental=1;
    if (Preview(a,Action::apply,{1,0,0,0})!=Result::level) return 9;
    Request r{s,Action::fill,{1,0,0,0}}, decoded;
    std::uint8_t buf[requestBytes]{};
    Write(buf,r);
    if (!Read(buf,sizeof(buf),decoded) || decoded.before.uid!=s.uid || decoded.counts!=r.counts ||
        decoded.before.costs!=s.costs || Read(buf,sizeof(buf)-1,decoded)) return 10;
    buf[stockBytes+5]=255;
    if (Read(buf,sizeof(buf),decoded)) return 11;
    r.action=Action::inspect;
    Write(buf,r);
    if (Read(buf,sizeof(buf),decoded)) return 12;
    // Exhaustive reference for bounded inventories, including cases where
    // largest-first is suboptimal and several selections have the same EXP.
    for (int stock=1;stock<256;++stock) {
        for (int i=0;i<4;++i) s.full[i]=(stock>>(i*2))&3;
        for (int goal=1;goal<22000;goal+=317) {
            s.costs[0]=goal;
            std::pair<int,int> best{100000,100000};
            for (int i=0;i<=s.full[0];++i) for (int j=0;j<=s.full[1];++j)
                for (int k=0;k<=s.full[2];++k) for (int l=0;l<=s.full[3];++l) {
                    int total=Total({i,j,k,l});
                    if (total>=goal) best=(std::min)(best,std::make_pair(total,i+j+k+l));
                }
            auto pick=Plan(s,2);
            for (int i=0;i<4;++i) if (pick[i]<0 || pick[i]>s.full[i]) return 13;
            if (best.first==100000) { if (Total(pick)) return 14; }
            else if (best!=std::make_pair(Total(pick),pick[0]+pick[1]+pick[2]+pick[3])) return 15;
        }
    }
    return EXIT_SUCCESS;
}
