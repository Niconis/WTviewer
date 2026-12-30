#include "timeline.hpp"
#include "validation.hpp"
#include <set>
#include <iomanip>
#include <fstream>

namespace wt {
void Timeline::csv(const fs::path& path,Ms start,Ms stop,const Layout& l) const {
    require(start<=stop);
    // Propulsive horsepower is a different measurement from reported shaft hp.
    constexpr int propulsive=MotorCount;
    std::set<std::pair<int,int>> columns;
    const bool rpm=l.has(EngineRpm),power=l.has(EnginePower),wep=l.has(Wep);
    const bool eff=l.has(PropEfficiency),cool=l.has(Cooling);
    auto standalone=[&](int m) { return (rpm && m==Rpm) || (power && (m==Hp || m==propulsive)) || (eff && m==Efficiency); };
    auto include=[&](const Engines& engines) {
        for(const auto& [id,engine]:engines) {
            for(int m=0;m<MotorCount;m++) {
                if(m==Hp && needsPropulsivePower(engine)) {
                    if(power || l.engines) columns.emplace(id,propulsive);
                } else if(engine[m] && ((l.engines && m<=Hp) || standalone(m))) columns.emplace(id,m);
            }
        }
    };
    Flight f;
    size_t cursor=0;
    if(start>0) seek(f,cursor,start-1);
    // Apply IDs at the cut before emitting the initial row. Otherwise a late
    // ID at exactly start produces both a blank and a populated ratio there.
    while(cursor<events.size() && events[cursor].t==start && events[cursor].indicators)
        f.push(event(cursor++));
    const bool initial=f.lastState>=0 && (cursor>=events.size() || events[cursor].t>start);
    if(l.engines || rpm || power || eff) {
        if(initial) include(f.engines);
        for(size_t j=cursor;j<events.size() && events[j].t<=stop;++j)
            if(!events[j].indicators) include(event(j).engines);
    }
    // A log may change aircraft. Never mix hp/kg and a dimensionless ratio
    // in the same column, even if the HUD uses the same slot for both.
    constexpr int powerRatio=Count;
    bool hasPowerRatio=false,hasThrustRatio=false;
    if(l.has(ThrustWeight)) {
        auto includeRatio=[&](const S& model) {
            if(usesPowerWeight(model)) hasPowerRatio=true;
            else if(!model.empty()) hasThrustRatio=true;
        };
        includeRatio(f.model);
        for(size_t j=cursor;j<events.size() && events[j].t<=stop;++j) {
            const auto& e=events[j];
            if(e.indicators && e.health==Health::online) includeRatio(types[e.payload].model);
        }
    }
    // Expand each selected engine reading at its chosen position, once per engine.
    std::vector<std::pair<int,int>> ordered;
    for(int i:l.order) {
        const auto motor=motorFor(i);
        if(motor!=MotorCount) {
            for(auto col:columns) if(col.second==motor || (motor==Hp && col.second==propulsive)) ordered.push_back(col);
        } else if(i==ThrustWeight) {
            if(hasThrustRatio || !hasPowerRatio) ordered.emplace_back(0,ThrustWeight);
            if(hasPowerRatio) ordered.emplace_back(0,powerRatio);
        } else {
            ordered.emplace_back(0,i);
            if(i==Cooling) ordered.emplace_back(0,OilCooling);
        }
    }
    for(auto col:columns) if(!standalone(col.second)) ordered.push_back(col);
    std::ofstream out;
    out.exceptions(std::ios::badbit|std::ios::failbit);
    out.open(path,std::ios::binary);
    out<<std::setprecision(12)<<"elapsed_ms,valid";
    for(auto [id,m]:ordered) {
        S key;
        if(!id) key=(m==powerRatio?powerWeightSpec:spec[m]).key;
        else if(m==propulsive) key="propulsive_power "+std::to_string(id)+", hp";
        else key=engineKey(id,m);
        out<<",\""<<key<<"\"";
    }
    out<<"\r\n";
    auto cell=[&](Num n) { out<<','; if(n) out<<*n; };
    auto emit=[&](Ms t) {
        f.refreshWep(t);
        out<<t<<','<<(f.state==Status::Flying?1:0);
        for(auto [id,m]:ordered) {
            if(!id) {
                if(m==powerRatio || m==ThrustWeight)
                    cell((m==powerRatio)==usesPowerWeight(f.model)?f.v[ThrustWeight]:Num{});
                else cell(f.v[m]);
                continue;
            }
            auto it=f.engines.find(id);
            if(it==f.engines.end()) { cell({}); continue; }
            const auto& engine=it->second;
            if(m==propulsive) cell(needsPropulsivePower(engine)?enginePower(engine,f.v[TAS]):Num{});
            else cell(m==Hp && needsPropulsivePower(engine)?Num{}:engine[m]);
        }
        out<<"\r\n";
    };
    if(initial) emit(start);
    for(;cursor<events.size() && events[cursor].t<=stop;cursor++) {
        auto a=event(cursor);
        const auto before=f.state;
        auto ratio=f.v[ThrustWeight];
        const bool hadWep=f.v[Wep].has_value(),hadBoost=f.v[Boost].has_value();
        auto previous=std::make_pair(f.v[Cooling],f.v[OilCooling]);
        f.push(a);
        // A deduplicated log can receive the aircraft ID after its only state.
        if(!a.indicators || before!=f.state || (l.has(ThrustWeight) && ratio!=f.v[ThrustWeight]) || (wep && hadWep!=f.v[Wep].has_value()) ||
           (l.has(Boost) && hadBoost!=f.v[Boost].has_value()) ||
           (cool && previous!=std::make_pair(f.v[Cooling],f.v[OilCooling]))) emit(a.t);
    }
    out.close();
}
}
