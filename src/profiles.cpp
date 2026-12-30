#include "codec.hpp"
#include "validation.hpp"
#include <set>
#include <fstream>

namespace wt {
namespace {
Json pack(const Layout& l) {
    return {{"fields",l.order},{"horizontal",l.horizontal},{"imperial",l.imperial},{"engines",l.engines},
        {"font",l.font},{"opacity",l.alpha},{"color",l.color},{"x",l.x},{"y",l.y}};
}
Layout unpack(const Json& j,int version) {
    Layout l;
    l.order=j.at("fields").get<std::vector<int>>();
    std::set<int> ids;
    for(int i:l.order) require(i>=0 && i<Count && ids.insert(i).second);
    require(!l.order.empty());
    // Migrate both standalone layouts and per-aircraft profiles in place.
    const bool oldFull=ids.size()==Range+1 && *ids.rbegin()==Range;
    const bool oldDefault=l.order==std::vector<int>{IAS,Alt,Climb,Load,Fuel};
    l.order.erase(std::remove_if(l.order.begin(),l.order.end(),[](int i) {
        return std::find(std::begin(displayFields),std::end(displayFields),i)==std::end(displayFields);
    }),l.order.end());
    if(oldDefault || l.order.empty()) l.order=Layout{}.order;
    if(oldFull) l.order.insert(l.order.end(),{Wep,Boost,EngineRpm,EnginePower,PropEfficiency,Cooling,Flaps,ThrustWeight});
    // Upgrade v1.1 layouts once. A later explicit choice to hide hp must stick.
    if(version==1 && l.has(EngineRpm) && !l.has(EnginePower))
        l.order.insert(std::next(std::find(l.order.begin(),l.order.end(),EngineRpm)),EnginePower);
    if(version<3 && l.has(EnginePower))
        for(int field:{PropEfficiency,Cooling,Flaps}) if(!l.has(field)) l.order.push_back(field);
    if(version<5 && l.has(Wep) && !l.has(Boost))
        l.order.insert(std::next(std::find(l.order.begin(),l.order.end(),Wep)),Boost);
    l.horizontal=j.at("horizontal"); l.imperial=j.at("imperial");
    l.engines=j.at("engines");
    l.font=j.at("font"); l.alpha=j.at("opacity"); l.color=j.at("color");
    l.x=j.at("x"); l.y=j.at("y");
    require(l.font>=12 && l.font<=32 && l.alpha>=0 && l.alpha<=100 && l.color>=0 && l.color<5);
    require((l.x==-1 && l.y==-1) || (l.x>=0 && l.x<=1 && l.y>=0 && l.y<=1));
    return l;
}
Json loadJson(const fs::path& file) {
    require(fs::file_size(file)<4194304);
    std::ifstream in(file);
    auto j=Json::parse(in);
    require(j.at("version")==1 || j.at("version")==2 || j.at("version")==3 || j.at("version")==4 || j.at("version")==5);
    return j;
}
void writeJson(const fs::path& file,const Json& j) {
    auto temp=file; temp+=L".tmp";
    std::ofstream out;
    out.exceptions(std::ios::failbit|std::ios::badbit);
    out.open(temp,std::ios::binary); out<<j.dump(2)<<'\n'; out.close();
    require(MoveFileExW(temp.c_str(),file.c_str(),MOVEFILE_WRITE_THROUGH|MOVEFILE_REPLACE_EXISTING)!=0);
}
}
void Profiles::save(const fs::path& path) const {
    Json list=Json::object();
    for(auto& [key,l]:models) list[key]=pack(l);
    writeJson(path,{{"version",5},{"visible",visible},{"common",pack(common)},{"models",list},
                    {"white_limits_c",white}});
}
void Profiles::load(const fs::path& path) {
    if(!fs::exists(path)) return;
    Profiles next;
    try {
        auto j=loadJson(path);
        int version=j.at("version");
        next.visible=j.at("visible"); next.common=unpack(j.at("common"),version);
        auto& list=j.at("models"); require(list.is_object());
        for(auto& [key,l]:list.items()) next.models[key]=unpack(l,version);
        if(version>=3 && j.contains("white_limits_c")) {
            next.white=j.at("white_limits_c").get<std::map<S,WhiteLimits>>();
            for(const auto& [id,whiteLimit]:next.white) require(validLimits(whiteLimit));
        }
    } catch(...) {
        *this=Profiles{};
        auto copy=path; copy+=".broken-"+stamp();
        fs::rename(path,copy);
        throw;
    }
    *this=std::move(next);
}
void saveLayout(const fs::path& p,const Layout& l) { writeJson(p,{{"version",5},{"layout",pack(l)}}); }
Layout loadLayout(const fs::path& p) {
    auto j=loadJson(p);
    return unpack(j.at("layout"),j.at("version"));
}
}
