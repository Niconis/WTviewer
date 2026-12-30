#include "timeline.hpp"

namespace wt {
Timeline example(int id) {
    Timeline s;
    for(int i=0;i<=600;i++) {
        const double t=i*.1;
        if(i%150==0) {
            Event a; a.indicators=true; a.health=Health::online; a.t=i*100;
            a.model=id==0?"p-51h-5_na":id==4 && i/150==1?"sample-twin":id==4 && i/150==2?"":"sample-01";
            s.add(a);
        }
        Event a; a.t=i*100; a.health=Health::online;
        a.values={398+60*sin(t*.16),1250+110*sin(t*.2),22*cos(t*.2),1.2+.6*sin(t*.8),
                  120-t*.5,441+55*sin(t*.16),.38+.08*sin(t*.16),2.8+sin(t*.42)};
        a.engines[1]={94,2550,82,91,1325.5};
        if(id==0 && ((i>=50 && i<200) || (i>=300 && i<500))) a.engines[1]={110,3000,86,97,2186.4};
        if(id==4 && i>=150 && i<300) a.engines[2]={92,2490,75,std::nullopt,1288.2};
        if(id==0 || id==4) {
            a.values[Flaps]=i<40?25.:0.;
            for(auto& [n,m]:a.engines) {
                m[Efficiency]=82.+3*sin(t*.16)-2*(n-1);
                m[Radiator]=*m[Throttle]>100?55:20;
                m[Manifold]=*m[Throttle]>100?3.:1.8;
            }
        }
        if(id==1) a.health=Health::inactive;
        if(id==2) { a.values[Fuel].reset(); a.values[Climb]=i<60?Num{0}:Num{}; }
        if(id==3 && i>=50 && i<100) a.health=Health::unavailable;
        s.add(a);
    }
    s.prepare();
    return s;
}
}
