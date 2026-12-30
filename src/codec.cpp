#include "codec.hpp"
#include <charconv>
#include <string_view>

namespace wt {
// Decode, recording and CSV export share the same canonical engine keys.
struct MotorKey { std::string_view name,suffix; };
static constexpr MotorKey motorKeys[]={
    {"throttle",", %"},{"RPM",""},{"oil temp",", C"},{"water temp",", C"},
    {"power",", hp"},{"efficiency",", %"},{"radiator",", %"},{"oil radiator",", %"},
    {"manifold pressure",", atm"},{"magneto",""},{"thrust",", kgs"}
};
static_assert(std::size(motorKeys)==MotorCount);

static Num number(const Json& j) {
    if(j.is_number()) {
        double n=j.get<double>();
        if(std::isfinite(n) && std::abs(n)<1.e8) return n;
    }
    return {};
}
Event decode(Ms t, bool indicators,const Json& d) {
    Event a;
    a.t=t; a.indicators=indicators;
    auto valid=d.find("valid");
    if(valid==d.end() || !valid->is_boolean()) { a.health=Health::malformed; return a; }
    a.health=*valid==true?Health::online:Health::inactive;
    if(!a.ok()) return a;
    if(indicators) {
        auto id=d.find("type");
        if(id!=d.end() && id->is_string()) {
            auto& name=id->get_ref<const S&>();
            if(name.size()<=128 && name.find_first_of("\r\n\t")==S::npos && name.find('\0')==S::npos)
                a.model=name;
        }
        if(auto it=d.find("wep_seed");it!=d.end() && it->is_array() && it->size()==4) {
            WepSeed seed{};
            for(size_t i=0;i<seed.size();++i) seed[i]=number(it->at(i)).value_or(-1);
            if(*std::min_element(seed.begin(),seed.end())>=0) a.seed=seed;
        }
        if(auto it=d.find("white_limits_c");it!=d.end() && it->is_array() && it->size()==2) {
            auto main=number(it->at(0)),oil=number(it->at(1));
            if(main && oil && validLimits({int(*main),int(*oil)})) a.calibrated={int(*main),int(*oil)};
        }
        return a;
    }
    for(int i=0;i<Energy;i++) {
        auto it=d.find(spec[i].key);
        if(it!=d.end()) a.values[i]=number(*it);
    }
    if(auto it=d.find(spec[Wep].key);it!=d.end()) a.values[Wep]=number(*it);
    if(auto it=d.find(spec[Flaps].key);it!=d.end()) {
        auto n=number(*it);
        if(n && *n>=0 && *n<=100) a.values[Flaps]=n;
    }
    for(const auto& [key,val]:d.items()) {
        const auto comma=key.find(',');
        const auto pos=key.rfind(' ',comma);
        if(pos==S::npos) continue;
        const std::string_view view=key;
        auto head=view.substr(0,pos);
        if(head=="oil_radiator") head="oil radiator";
        const auto suffix=comma==S::npos?std::string_view{}:view.substr(comma);
        int kind=0;
        while(kind<MotorCount && (motorKeys[kind].name!=head || motorKeys[kind].suffix!=suffix)) ++kind;
        if(kind==MotorCount) continue;
        int id=0;
        const auto end=key.data()+std::min(comma,key.size());
        auto r=std::from_chars(key.data()+pos+1,end,id);
        auto n=number(val);
        if(kind>=Efficiency && kind<=OilRadiator && n && (*n<0 || *n>100)) continue;
        if(n && r.ec==std::errc{} && r.ptr==end && id>0 && id<=128) a.engines[id][kind]=n;
    }
    // Jets can report a placeholder zero for a propeller they do not have.
    for(auto& entry:a.engines) {
        auto& motor=entry.second;
        if(motor[Thrust] && jetMotor(motor) && motor[Efficiency]==0) motor[Efficiency].reset();
    }
    // Some hangar aircraft publish valid telemetry with an empty preview
    // tank. Don't confuse an engine-off aircraft on an active map with it.
    auto kg=[&](const char* key) {
        auto it=d.find(key);
        return it==d.end()?-1.:number(*it).value_or(-1.);
    };
    a.tanks={kg("Mfuel0, kg"),kg("Mfuel0 1, kg"),kg("Mfuel 1, kg"),kg("Mfuel 2, kg"),kg("Mfuel 3, kg")};
    a.parkedPreview=a.tanks.mainCapacity>0 && a.values[Fuel]==0 &&
        a.values[IAS]==0 && a.values[TAS]==0 && !a.engines.empty() &&
        std::all_of(a.engines.begin(),a.engines.end(),[](const auto& entry) {
            auto& m=entry.second; return m[Rpm]==0 && m[Throttle]==0 && m[Hp].value_or(0)==0;
        });
    return a;
}
Event mapStatus(Ms t,const Json& data) {
    Event a; a.t=t; a.mapInfo=true; a.health=Health::malformed;
    if(data.is_object()) {
        auto valid=data.find("valid");
        if(valid!=data.end() && valid->is_boolean()) a.health=*valid==true?Health::online:Health::inactive;
        else if(valid==data.end() && data.contains("map_min") && data.contains("map_max")) a.health=Health::online;
    }
    return a;
}
S engineKey(int id,int m) {
    const auto& key=motorKeys[m];
    S result(key.name);
    result+=' ';
    result+=std::to_string(id);
    result+=key.suffix;
    return result;
}
static void rawFields(Json& d,const Event& a,const Layout& l) {
    const bool wep=l.has(Wep),timers=wep || l.has(Boost),rpm=l.has(EngineRpm),power=l.has(EnginePower);
    const bool cool=l.has(Cooling),eff=l.has(PropEfficiency),ratio=l.has(ThrustWeight);
    const bool derived=(power || l.engines) && std::any_of(a.engines.begin(),a.engines.end(),
        [](const auto& entry){return needsPropulsivePower(entry.second);});
    // The full preset still records the overview and replay chart series.
    const bool full=l.engines && l.order.size()==std::size(displayFields);
    for(int i=0;i<Energy;i++) {
        bool chosen=((derived || ratio) && i==TAS) || full || l.has(i) || ((i==Alt || i==TAS) && (l.has(Energy) || l.has(Rate))) ||
            (i==Fuel && (l.has(Range) || timers || ratio)) || (cool && (i==IAS || i==Alt));
        if(chosen && a.values[i]) d[spec[i].key]=*a.values[i];
    }
    if(l.has(Flaps) && a.values[Flaps]) d[spec[Flaps].key]=*a.values[Flaps];
    if(timers && a.tanks.capacity>=0) {
        if(a.tanks.mainCapacity>=0) d["Mfuel0, kg"]=a.tanks.mainCapacity;
        d["Mfuel0 1, kg"]=a.tanks.capacity;
    }
    if(l.has(Boost) || ratio) {
        if(a.tanks.mass>=0) d["Mfuel 1, kg"]=a.tanks.mass;
        if(a.tanks.second>=0) d["Mfuel 2, kg"]=a.tanks.second;
        if(a.tanks.third>=0) d["Mfuel 3, kg"]=a.tanks.third;
    }
    // A recording can start after some of the injection supply has been used.
    if(wep && a.values[Wep]) d[spec[Wep].key]=*a.values[Wep];
    for(auto& [id,motor]:a.engines) for(int m=0;m<MotorCount;m++) {
        bool chosen=(l.engines && m<=Hp) || (m==Rpm && (timers || rpm)) || (m==Throttle && timers) ||
                    (m==Hp && (power || ratio)) || (m==Efficiency && (eff || ratio)) || (cool && m!=Efficiency && m!=Thrust) ||
                    (m==Thrust && (ratio || derived || (timers && jetMotor(motor)))) ||
                    (m==Magneto && motor[Hp]==0 && (power || l.engines)) ||
                    // Once thrust is recorded, retain the evidence used to rule out jet reheat.
                    (timers && (ratio || derived) && motor[Thrust] && !jetMotor(motor) &&
                     (m==Magneto || m==Manifold || m==Hp || m==Efficiency));
        if(chosen && motor[m]) d[engineKey(id,m)]=*motor[m];
    }
}
Json row(const Event& a,const Layout& l,Ms base) {
    Json j={{"elapsed_ms",std::max(0LL,a.t-base)},{"endpoint",a.indicators?"/indicators":"/state"}};
    if(!receivedData(a.health)) {
        j["type"]=a.health==Health::malformed?"invalid_response":"unavailable";
        return j;
    }
    j["type"]="snapshot";
    Json d={{"valid",a.ok()}};
    if(a.ok()) {
        if(a.indicators) {
            d["type"]=a.model;
            if((l.has(Wep) || l.has(Boost)) && a.seed) d["wep_seed"]=*a.seed;
            if(l.has(Cooling) && validLimits(a.calibrated)) d["white_limits_c"]=a.calibrated;
        }
        else rawFields(d,a,l);
    }
    j["data"]=std::move(d);
    return j;
}
}
