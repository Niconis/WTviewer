#pragma once
#include "core.hpp"

namespace wt {
struct Layout {
    std::vector<int> order{Load,Fuel,Energy,Rate,Range,Wep,Boost,EngineRpm,EnginePower,PropEfficiency,Cooling,Flaps,ThrustWeight};
    bool horizontal=false, imperial=false, engines=false;
    int font=18, alpha=78, color=0;
    double x=-1, y=-1;
    bool has(int i) const { return std::find(order.begin(),order.end(),i)!=order.end(); }
    void full() { order.assign(std::begin(displayFields),std::end(displayFields)); engines=true; }
};
struct Profiles {
    bool visible=true;
    Layout common;
    std::map<S,Layout> models;
    std::map<S,WhiteLimits> white;
    bool bound(const S& id) const { return !id.empty() && models.count(id); }
    Layout& get(const S& id) { return bound(id) ? models.at(id) : common; }
    void load(const fs::path& path);
    void save(const fs::path& path) const;
};
struct HudSize {
    int cols=1, width=0, height=0;
    int caption=0, colWidth=0, labelWidth=0, unitWidth=0;
    float scale=1;
    RECT rect{};
};
HudSize measureHud(const Layout& l,RECT anchor,int fields,int engines);
void saveLayout(const fs::path& path, const Layout& l);
Layout loadLayout(const fs::path& path);
}
