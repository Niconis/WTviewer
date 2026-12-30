#include "core.hpp"
#include <string_view>

namespace wt {
struct ThermalChannel {
    double target, closed, exponent, inertia;
    double idle, normal, peak; // equilibrium rise over ambient (degrees C)
};
struct ThermalModel {
    std::string_view name;
    int controls, pitch, testedSpeed, nominalSpeed;
    double effectiveSpeed, idlePressure, normalPressure, peakPressure;
    ThermalChannel main, oil;
};
namespace {
constexpr int mainControl=1,oilControl=2,commonControl=4;
constexpr ThermalModel aircraft[]={
#include "thermal_data.inc"
};
using Trend=std::deque<CoolingGuide::Sample>;
double proportion(double p) { return std::clamp(p,0.,1.); }
double blend(double a,double b,double weight) { return a+(b-a)*proportion(weight); }

// Approximate prop wash at low speed and diminishing gains above the FM
// reference speed. This is a prior for a cold engine, not an in-game sensor.
double airflow(const ThermalModel& m,double ias) {
    const double x=std::clamp(ias/m.effectiveSpeed,0.,4.);
    return .55+.55*(1-std::exp(-1.7*x));
}
double load(const ThermalModel& m,const ThermalChannel& c,Num pressure,double throttle) {
    if(pressure && *pressure>0 && m.peakPressure>m.normalPressure && m.normalPressure>m.idlePressure) {
        if(*pressure>m.normalPressure)
            return blend(c.normal,c.peak,(*pressure-m.normalPressure)/(m.peakPressure-m.normalPressure));
        return blend(c.idle,c.normal,(*pressure-m.idlePressure)/(m.normalPressure-m.idlePressure));
    }
    return throttle>100?blend(c.normal,c.peak,(throttle-100)/10):blend(c.idle,c.normal,throttle/100);
}
double conduction(const ThermalChannel& c,double opening) {
    return 1-(1-c.closed)*std::pow(1-proportion(opening/100),c.exponent);
}
// Invert the same monotone response and round UP to a whole slider step.
Num required(const ThermalChannel& c,double heat,double air,bool& insufficient) {
    if(c.target<=air || c.exponent<=0) return {};
    const double ratio=heat/(c.target-air);
    if(ratio>1.000001) insufficient=true;
    if(ratio>=1) return 100.;
    if(ratio<=c.closed) return 0.;
    double fraction=1-std::pow(proportion((1-ratio)/(1-c.closed)),1/c.exponent);
    // Near full opening the response flattens. Check the preceding step in
    // conductance space, where roundoff isn't amplified by the inverse.
    const double lower=std::floor(100*fraction);
    return conduction(c,lower)+1.e-14>=ratio?lower:lower+1;
}
void takeMax(Num& current,Num value) {
    if(value && (!current || *current<*value)) current=value;
}

// Refine the prior using a bounded history. Integer temperatures can stay
// unchanged between ticks. Use elapsed time, not the number of packets.
Num observe(Trend& history,Ms t,const ThermalChannel& c,double temp,Num opening,double heat,double air,bool& insufficient) {
    if(!history.empty() && (t<history.back().t || t-history.back().t>=staleMs ||
       std::abs(history.back().heat-heat)>std::abs(heat)*.12 ||
       std::abs(history.back().temperature-temp)>5)) history.clear();
    while(history.size()>1 && history[1].t<=t-10000) history.pop_front();
    if(history.empty() || t-history.back().t>=200)
        history.push_back({t,temp,opening,heat,opening?conduction(c,*opening):0.});
    const double span=(t-history.front().t)/1000.;
    if(span<4) return required(c,heat,air,insufficient);
    // For steep response curves even two adjacent positions can round to
    // identical conductance. Preserve the actual measured equilibrium.
    if(span>=10 && opening && temp==c.target && std::all_of(history.begin(),history.end(),[&](const auto& s) {
        return s.temperature==temp && s.opening==opening && s.heat==heat;
    })) return std::ceil(*opening);
    double sum=0,meanHeat=0,recentHeat=0,recentCount=0;
    double timeSum=0,tempSum=0,squares=0,products=0;
    bool measured=opening.has_value();
    for(const auto& s:history) {
        if(!s.opening) measured=false;
        else sum+=s.conductance*(s.temperature-air);
        meanHeat+=s.heat;
        if(t-s.t<=1000) { recentHeat+=s.heat; ++recentCount; }
        double dt=(s.t-history.front().t)/1000.;
        timeSum+=dt; tempSum+=s.temperature;
        squares+=dt*dt; products+=dt*s.temperature;
    }
    // Regress against actual timestamps so a single 1 C display step cannot
    // produce a sudden full-window slope change at either boundary.
    const double count=double(history.size());
    const double slope=(count*products-timeSum*tempSum)/(count*squares-timeSum*timeSum);
    if(recentCount) heat=recentHeat/recentCount;
    const double drift=std::clamp(slope*25*c.inertia,-.4*heat,.4*heat);
    const double confidence=proportion((span-4)/6)*proportion(1-std::abs(temp-c.target)/40);
    if(!measured) {
        // No oil flap readback on some independent circuits. A stationary
        // temperature alone cannot identify their current opening.
        heat+=confidence*(.5*drift+std::max(0.,temp-c.target));
    } else {
        double observed=(sum-meanHeat)/count+heat+drift;
        heat=blend(heat,observed,confidence);
    }
    return required(c,heat,air,insufficient);
}
W percent(Num value) { return value?fixed(*value)+L"%":L"—"; }
}

std::vector<S> thermalModels() {
    std::vector<S> ids;
    for(const auto& plane:aircraft) if(plane.name!="dummy_plane") ids.emplace_back(plane.name);
    return ids;
}
void CoolingGuide::configure(const S& model) {
    *this={};
    S key=model;
    for(char& c:key) if(c>='A' && c<='Z') c=char(c-'A'+'a');
    auto it=std::lower_bound(std::begin(aircraft),std::end(aircraft),std::string_view(key),
        [](const ThermalModel& m,std::string_view id){return m.name<id;});
    if(it!=std::end(aircraft) && it->name==key) profile=it;
}
bool CoolingGuide::linked() const { return profile && (profile->controls&commonControl); }
WhiteLimits CoolingGuide::limits() const {
    if(!profile || !profile->controls || !profile->main.target || !profile->oil.target) return {};
    if(validLimits(calibrated)) return calibrated;
    return {int(profile->main.target),int(profile->oil.target)};
}
void CoolingGuide::update(Ms t,Values& v,const Engines& engines) {
    v[Cooling]=v[OilCooling]={};
    insufficient=false;
    if(!profile || !profile->controls || engines.empty() || !v[IAS] || *v[IAS]<0 || !v[Alt]) {
        trends.clear(); return;
    }
    auto m=*profile;
    const auto targetC=limits();
    m.main.target=targetC[0]; m.oil.target=targetC[1];
    const double air=15-.0065*std::clamp(*v[Alt],-500.,11000.);
    const double flow=airflow(m,*v[IAS]);
    bool missingMain=false,missingOil=false;
    for(auto it=trends.begin();it!=trends.end();) {
        if(!engines.count(it->first.first)) it=trends.erase(it);
        else ++it;
    }
    for(const auto& [id,motor]:engines) {
        // A turning engine can report zero shaft power for individual ticks.
        // Keep its temperature trend unless it actually stops or is switched off.
        if(motor[Rpm].value_or(1)<=0 || motor[Magneto].value_or(1)==0 ||
           (!motor[Rpm] && motor[Hp].value_or(1)<=0)) {
            trends.erase({id,Water}); trends.erase({id,Oil}); continue;
        }
        auto channel=[&](const ThermalChannel& c,Motor sensor,Num opening)->Num {
            auto& q=trends[{id,sensor}];
            auto temp=motor[sensor];
            if(!temp || *temp< -80 || *temp>500 || !c.target || !motor[Throttle]) {
                q.clear(); return {};
            }
            double heat=load(m,c,motor[Manifold],*motor[Throttle])/flow;
            return observe(q,t,c,*temp,opening,heat,air,insufficient);
        };
        if(m.controls&mainControl) {
            auto water=channel(m.main,Water,motor[Radiator]);
            if(!water) missingMain=true;
            takeMax(v[Cooling],water);
        }
        if(linked() || (m.controls&oilControl)) {
            auto oil=channel(m.oil,Oil,linked()?motor[Radiator]:motor[OilRadiator]);
            if(!oil) missingOil=true;
            takeMax(v[linked()?Cooling:OilCooling],oil);
        }
    }
    if(missingMain || (linked() && missingOil)) v[Cooling].reset();
    if(missingOil) v[OilCooling].reset();
    if(!v[Cooling] && !v[OilCooling]) insufficient=false;
}

W CoolingGuide::target(bool imperial) const {
    auto targets=limits();
    if(!targets[0]) return {};
    auto degrees=[imperial](double temp)->W {
        return !temp?L"—":fixed(imperial?temp*1.8+32:temp);
    };
    W u=imperial?L"°F":L"°C";
    return W(validLimits(calibrated)?L"已校准  ":L"白温  ")+L"主 "+degrees(targets[0])+u+L"   油 "+degrees(targets[1])+u;
}
W CoolingGuide::speedReference(bool imperial) const {
    if(!profile) return {};
    if(!profile->testedSpeed) return L"短时参考 · 未实测";
    return L"短时测速  "+fixed(profile->testedSpeed*(imperial?spec[TAS].factor:1.))+L" "+unit(TAS,imperial);
}
W CoolingGuide::settings() const {
    if(!profile) return L"暂无该机型的桨距和散热器资料";
    const auto& m=*profile;
    W pitch=m.pitch>0?percent(m.pitch):m.pitch==-1?L"自动":m.pitch==-2?L"不可调":L"—";
    W main=m.controls&mainControl?L"0%":L"不可调";
    W oil=linked()?L"联动":(m.controls&oilControl)?L"0%":L"不可调";
    return L"桨距  "+pitch+L"       散热器  "+main+L"       滑油散热器  "+oil;
}
W CoolingGuide::seaLevel() const {
    if(!profile) return {};
    auto m=*profile;
    const auto targetC=limits();
    m.main.target=targetC[0]; m.oil.target=targetC[1];
    if(!m.controls) return L"该机型无手动散热器";
    double speed=m.testedSpeed?m.testedSpeed:m.nominalSpeed;
    double flow=airflow(m,speed);
    bool limit=false;
    auto main=(m.controls&mainControl)?required(m.main,m.main.peak/flow,15,limit):Num{};
    auto oil=(linked() || (m.controls&oilControl))?required(m.oil,m.oil.peak/flow,15,limit):Num{};
    if(linked()) {
        if(main && oil) takeMax(main,oil);
        else main.reset();
    }
    if(!main && (!oil || linked())) return L"白温开度暂无估算";
    W values=linked()?L"联动  "+percent(main):L"主  "+percent(main)+L"    油  "+percent(oil);
    return L"海平面白温估算    "+values+(limit?L"    满开仍可能过热":L"");
}
}
