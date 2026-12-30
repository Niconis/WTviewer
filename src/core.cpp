#include "core.hpp"

namespace wt {
W wide(const S& s) {
    int n=MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,nullptr,0);
    if(n<2) return {};
    W text(n,0);
    MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,text.data(),n);
    text.pop_back();
    return text;
}
W fixed(double n,int prec) {
    wchar_t buf[64]{};
    swprintf_s(buf,L"%.*f",prec,n==0?0:n);
    return buf;
}
W duration(Ms t) {
    wchar_t buf[64]{};
    t=std::max(0LL,t)/1000;
    swprintf_s(buf,L"%02lld:%02lld",t/60,t%60);
    return buf;
}
S stamp() {
    SYSTEMTIME t; GetLocalTime(&t);
    char buf[64];
    sprintf_s(buf,"%04u%02u%02u_%02u%02u%02u_%03u",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
    return buf;
}
void Estimates::apply(Ms t,Values& v) {
    auto slope=[t](auto& q,Ms window,double now)->Num {
        if(!q.empty() && q.back().first==t) q.pop_back();
        q.emplace_back(t,now);
        while(q.size()>1 && q[1].first<=t-window) q.pop_front();
        if(t-q.front().first<window) return {};
        // Interpolate the window boundary to avoid integer timer jitter.
        auto [t0,x0]=q[0]; auto [t1,x1]=q[1];
        const double origin=x0+(x1-x0)*double(t-window-t0)/double(t1-t0);
        return (now-origin)*1000./double(window);
    };
    v[Energy]=v[Rate]=v[Range]={};
    if(v[TAS] && v[Alt]) {
        const double speed=*v[TAS]/3.6;
        v[Energy]=*v[Alt]+speed*speed/(2*9.80665);
        v[Rate]=slope(e,2000,*v[Energy]);
    } else e.clear();
    v[Range]=endurance(t,v[Fuel]);
}
Num Estimates::endurance(Ms t,Num fuel) {
    // 8111 usually reports whole kilograms. Compare completed consumption
    // intervals, not the two quantized endpoints of a fixed time window.
    if(!fuel || *fuel<0 || !lastFuel || t<lastFuelTime || *fuel>*lastFuel ||
       (!drops.empty() && t-drops.back().first>180000) ||
       (*lastFuel-*fuel>5 && t-lastFuelTime<1000)) {
        drops.clear(); remaining.reset(); fuelStart=lastFuelTime=t;
        lastFuel=fuel && *fuel>=0?fuel:Num{};
        return lastFuel==0?Num{0}:Num{};
    }
    const double dt=(t-lastFuelTime)*.001;
    lastFuelTime=t;
    if(*fuel==0) {
        drops.clear(); lastFuel=0; remaining.reset(); return 0.;
    }
    if(*fuel<*lastFuel) {
        if(!drops.empty() && drops.back().first==t) drops.pop_back();
        drops.emplace_back(t,*fuel);
        lastFuel=fuel;
        while(drops.size()>3 && (drops[1].first<=t-40000 || drops.size()>512)) drops.pop_front();
    }
    // The first drop may arrive partway through a kilogram. Only use its
    // timestamp as the start of the first complete interval.
    if(t-fuelStart<20000 || drops.size()<2) return {};
    const auto [start,initial]=drops.front();
    const auto [end,current]=drops.back();
    const double span=(end-start)*.001;
    const double age=(t-end)*.001;
    const double interval=span/(drops.size()-1);
    if(age>std::clamp(2.5*interval,20.,180.)) {
        drops.clear(); remaining.reset(); fuelStart=t; return {};
    }
    if(span<1 || initial<=current) return {};
    const double target=std::max(0.,current*span/(initial-current)-age);
    if(!remaining) remaining=target;
    else {
        // Count down between fuel ticks. Ease in genuine changes of burn rate,
        // limiting the correction even when the reported mass changes in steps.
        const double predicted=*remaining-dt;
        double correction=(target-predicted)*(-std::expm1(-dt/10.));
        remaining=std::max(0.,predicted+std::clamp(correction,-6.*dt,6.*dt));
    }
    return remaining;
}
void Flight::clear(Status s) {
    v={}; tanks={}; engines.clear(); history={}; state=s;
    if(inferred) { model.clear(); previousModel.clear(); inferred=false; }
    cooling.trends.clear(); cooling.insufficient=false;
    if(s==Status::Waiting) wep.configure(previousModel);
    else wep.interrupt();
}
void Flight::refreshWep(Ms now) {
    const bool active=state==Status::Flying && !model.empty();
    v[Wep]=active?wep.remaining(now):Num{};
    v[Boost]=active?wep.boostRemaining(now):Num{};
}
namespace {
struct AircraftMass { const char* name; double emptyKg; int engines; };
constexpr AircraftMass aircraftMasses[]={
#include "mass_data.inc"
};
Num thrustWeight(const Flight& f) {
    if(f.model.empty() || !f.v[Fuel] || *f.v[Fuel]<0 || f.engines.empty()) return {};
    auto it=std::lower_bound(std::begin(aircraftMasses),std::end(aircraftMasses),f.model,
        [](const AircraftMass& a,const S& id){return a.name<id;});
    if(it==std::end(aircraftMasses) || it->name!=f.model) return {};
    double thrust=0,kg=it->emptyKg+*f.v[Fuel];
    for(double extra:{f.tanks.mass,f.tanks.second,f.tanks.third}) if(extra>0) kg+=extra;
    for(int id=1;id<=it->engines;++id) if(!f.engines.count(id)) return {};
    for(const auto& entry:f.engines) {
        auto force=entry.second[Thrust];
        if(!force) return {};
        thrust+=*force;
    }
    return thrust/kg;
}
}
std::vector<S> massModels() {
    std::vector<S> ids;
    for(const auto& a:aircraftMasses) ids.emplace_back(a.name);
    return ids;
}
void Flight::push(const Event& a) {
    if(a.indicators) {
        // /indicators can remain invalid for the entire test flight.
        // Never let an empty response erase an ID supported by /state.
        if((!a.ok() || a.model.empty()) && state==Status::Flying &&
           (inferred || (tanks.mainCapacity==833 && tanks.capacity==1700 &&
            (model=="me-262c-2b" || model=="me-262c-1a")))) {
            inferred=true;
            refreshWep(a.t);
            return;
        }
        const bool changed=a.ok()?model!=a.model:!model.empty();
        const bool correcting=inferred && (a.model=="me-262c-1a" || a.model=="me-262c-2b");
        inferred=false;
        model=a.ok()?a.model:S{};
        if(!model.empty() && previousModel!=model) {
            if(!previousModel.empty() && !correcting) clear(Status::Waiting);
            previousModel=model;
            wep.configure(model);
            if(a.seed) wep.restore(*a.seed);
            // /state and /indicators are polled independently.
            if(state==Status::Flying) wep.update(lastState,engines,v[Fuel],{},false,tanks);
        }
        if(changed || cooling.calibrated!=a.calibrated) {
            if(changed) {
                cooling.configure(model);
                v[ThrustWeight]=thrustWeight(*this);
            }
            cooling.calibrated=a.calibrated;
            cooling.update(lastState,v,engines);
        }
        refreshWep(a.t);
        lastType=a.t;
        return;
    }
    if(!a.ok()) {
        clear(a.health==Health::inactive?Status::Waiting:
            (lastState<0?Status::Offline:Status::Lost));
        return;
    }
    bool refilled=v[Fuel] && a.values[Fuel] && *a.values[Fuel]>*v[Fuel];
    lastState=a.t; state=Status::Flying;
    v=a.values; engines=a.engines; tanks=a.tanks;
    if(model.empty() || inferred) {
        // Both Me 262 C variants have 833 / 1700 kg tanks. Only the C-2b
        // exceeds the C-1a's 9000 rpm limit in normal operation.
        S id;
        if(tanks.mainCapacity==833 && tanks.capacity==1700 && engines.count(1) && engines.count(2)) {
            const auto rpm=std::max(engines.at(1)[Rpm],engines.at(2)[Rpm]);
            if(model=="me-262c-1a") id=model;
            else if(model=="me-262c-2b" || rpm>9000) id="me-262c-2b";
            else id="me-262c";
        }
        if(id!=model) {
            model=previousModel=id;
            inferred=!id.empty();
            wep.configure(id);
            cooling.configure(id);
        }
    }
    v[ThrustWeight]=thrustWeight(*this);
    wep.update(a.t,engines,v[Fuel],v[Wep],refilled,tanks);
    refreshWep(a.t);
    history.apply(a.t,v);
    if(refilled) cooling.trends.clear();
    cooling.update(a.t,v,engines);
}
std::optional<Event> Flight::timeout(Ms now,bool indicators) const {
    if(indicators?(model.empty() || inferred):state!=Status::Flying) return {};
    const Ms deadline=(indicators?lastType:lastState)+staleMs;
    if(now<deadline) return {};
    Event e;
    e.t=deadline; e.indicators=indicators;
    e.health=Health::unavailable; e.error=ERROR_TIMEOUT;
    return e;
}
W Flight::value(int i,bool imperial,int engine) const {
    const auto motor=motorFor(i);
    if(motor!=MotorCount) {
        for(const auto& [id,m]:engines) {
            if(engine && id!=engine) continue;
            auto n=motor==Hp?enginePower(m,v[TAS]):m[motor];
            if(n) return fixed(*n,*n==0?0:spec[i].decimals);
        }
        return L"—";
    }
    if(i==Cooling && (v[Cooling] || v[OilCooling])) {
        auto part=[](Num n)->W {return n?fixed(*n)+L"%":L"—";};
        if(cooling.linked()) return L"联动 "+part(v[Cooling]);
        return L"主 "+part(v[Cooling])+L"  油 "+part(v[OilCooling]);
    }
    if(!v[i]) return L"—";
    if(i==Range || i==Wep || i==Boost) return duration(Ms(std::round(*v[i]))*1000);
    auto n=*v[i]*(imperial?spec[i].factor:1.);
    return fixed(n,n==0?0:spec[i].decimals);
}
}
