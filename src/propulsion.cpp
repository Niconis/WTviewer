#include "core.hpp"
#include <string_view>

namespace wt {
namespace {
struct AircraftMass {
    const char* name;
    double emptyKg;
    // One character per engine, in 8111 order. See tools/mass_table.py.
    std::string_view kinds;
    bool pistonOnly() const { return kinds.find_first_not_of('P')==kinds.npos; }
};
constexpr AircraftMass aircraftMasses[]={
#include "mass_data.inc"
};
const AircraftMass* aircraftMass(const S& model) {
    if(model.empty()) return nullptr;
    S key=model;
    for(char& c:key) if(c>='A' && c<='Z') c=char(c-'A'+'a');
    auto it=std::lower_bound(std::begin(aircraftMasses),std::end(aircraftMasses),key,
        [](const AircraftMass& a,const S& id){return a.name<id;});
    return it!=std::end(aircraftMasses) && it->name==key?it:nullptr;
}
Num thrustKgf(const MotorData& m,char kind,Num tas) {
    // Measured thrust already includes the propeller contribution. Never add
    // a second estimate from the same engine's shaft power.
    if(kind!='P' && kind!='T') return m[Thrust];
    // Only replace a reported zero when shaft power, efficiency and
    // airspeed all indicate positive propulsive work.
    if(m[Thrust] && *m[Thrust]!=0) return m[Thrust];
    if(m[Hp]==0) return 0.;
    if(m[Hp]>0 && m[Efficiency]>0 && tas>0)
        return *m[Hp]*(*m[Efficiency]/100.) / hpPerKgf(*tas);
    return m[Thrust];
}
}
std::vector<S> massModels() {
    std::vector<S> ids;
    for(const auto& a:aircraftMasses) ids.emplace_back(a.name);
    return ids;
}
bool usesPowerWeight(const S& model) {
    auto aircraft=aircraftMass(model);
    return aircraft && aircraft->pistonOnly();
}
const Spec& Flight::field(int i) const {
    return i==ThrustWeight && usesPowerWeight(model)?powerWeightSpec:spec[i];
}
Num Flight::propulsionRatio() const {
    const auto* aircraft=aircraftMass(model);
    if(!aircraft || !v[Fuel] || *v[Fuel]<0 || engines.empty()) return {};
    double kg=aircraft->emptyKg+*v[Fuel];
    for(double extra:{tanks.mass,tanks.second,tanks.third}) if(extra>0) kg+=extra;
    const bool power=aircraft->pistonOnly();
    const auto kinds=aircraft->kinds;
    double total=0;
    for(size_t i=0;i<kinds.size();++i) {
        auto it=engines.find(int(i)+1);
        if(it==engines.end()) {
            // Jettisoned or unequipped boosters can disappear from /state.
            if(kinds[i]=='R' && kinds.front()!='R') continue;
            return {};
        }
        const auto& motor=it->second;
        Num reading=power?motor[Hp]:thrustKgf(motor,kinds[i],v[TAS]);
        if(!reading) return {};
        total+=*reading;
    }
    return total/kg;
}
}
