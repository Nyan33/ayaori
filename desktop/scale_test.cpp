// SPDX-License-Identifier: GPL-3.0-only
#include "scale.hpp"
#include <cstdio>
#include <cstdlib>

int main(){
    using namespace ui;
    static_assert(Scale{0,1,true}.nudge(60,1)==62);
    static_assert(Scale{0,1,true}.nudge(60,-1)==59);
    static_assert(Scale{0,1,true}.drag(61,0)==61);
    static_assert(Scale{0,1,true}.nudge(61,12)==73);
    static_assert(Scale{0,1,true}.nudge(26,-12)==14);
    static_assert(Scale{0,1,true}.nudge(12,-12)==12);
    static_assert(Scale{0,1,true}.nudge(107,1)==107);
    static_assert(Scale{0,1,true}.nearest(61)==60);
    static_assert(Scale{0,1,true}.nearest(61,1)==62);
    static_assert(Scale{0,2,true}.nearest(63)==63);
    static_assert(Scale{9,2,true}.contains(60) && !Scale{9,2,true}.contains(61));
    for(int mode=0;mode<int(modes.size());++mode)for(int root=0;root<12;++root){
        Scale s{root,mode,true},guide{root,mode,false};
        for(int p=Scale::low;p<=Scale::high;++p){
            if(guide.nearest(p)!=p || guide.drag(p,0)!=p || s.drag(p,0)!=p)return 1;
            if(s.nearest(p)!=p && s.contains(p))return 2;
            if(s.tonic(p)!=(mode!=0 && p%12==root))return 3;
            for(int direction:{-1,0,1}){
                const int match=s.nearest(p,direction);
                if(!s.contains(match))return 4;
                for(int q=Scale::low;q<=Scale::high;++q)
                    if(s.contains(q)&&std::abs(q-p)<std::abs(match-p))return 5;
                const int next=s.nudge(p,direction);
                if(next!=p && (!s.contains(next) || (next-p)*direction<=0))return 6;
                if(direction)for(int q=p+direction;q>=Scale::low && q<=Scale::high;q+=direction){
                    if(!s.contains(q))continue;
                    if(next!=q)return 7;
                    break;
                }
            }
        }
    }
    std::puts("Scale guide, nearest-note snapping and nudges: 12 roots, 16 modes, 96 keys verified");
}
