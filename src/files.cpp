#include "core.hpp"
#include <set>
#include <iomanip>

namespace wt {
namespace {
void require(bool ok) { if(!ok) throw std::runtime_error("invalid data"); }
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
S engineKey(int id,int m) {
    static const S names[]={"throttle ","RPM ","oil temp ","water temp ","power ","efficiency ",
                            "radiator ","oil radiator ","manifold pressure ","magneto ","thrust "};
    static const S suffix[]={", %","",", C",", C",", hp",", %",", %",", %",", atm","",", kgs"};
    static_assert(std::size(names)==MotorCount && std::size(suffix)==MotorCount);
    return names[m]+std::to_string(id)+suffix[m];
}
void rawFields(Json& d,const Event& a,const Layout& l) {
    const bool wep=l.has(Wep),timers=wep || l.has(Boost),rpm=l.has(EngineRpm),power=l.has(EnginePower);
    const bool cool=l.has(Cooling),eff=l.has(PropEfficiency),ratio=l.has(ThrustWeight);
    const bool derived=(power || l.engines) && std::any_of(a.engines.begin(),a.engines.end(),
        [](const auto& entry){return needsPropulsivePower(entry.second);});
    // The full preset still records the overview and replay chart series.
    const bool full=l.engines && l.order.size()==std::size(displayFields);
    for(int i=0;i<Energy;i++) {
        bool chosen=(derived && i==TAS) || full || l.has(i) || ((i==Alt || i==TAS) && (l.has(Energy) || l.has(Rate))) ||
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
                    (m==Hp && power) || (m==Efficiency && eff) || (cool && m!=Efficiency && m!=Thrust) ||
                    (m==Thrust && (ratio || derived || (timers && jetMotor(motor)))) ||
                    (m==Magneto && motor[Hp]==0 && (power || l.engines)) ||
                    // Once thrust is recorded, retain the evidence used to rule out jet reheat.
                    (timers && (ratio || derived) && motor[Thrust] && !jetMotor(motor) &&
                     (m==Magneto || m==Manifold || m==Hp || m==Efficiency));
        if(chosen && motor[m]) d[engineKey(id,m)]=*motor[m];
    }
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
void Recorder::start(const fs::path& path,Ms now,const Layout& l) {
    require(!on() && !fs::exists(path));
    base=now; selection=l;
    out.clear(); out.open(path,std::ios::binary);
    out<<"{\"type\":\"start\",\"format_version\":1,\"elapsed_ms\":0}\n"<<std::flush;
    if(!out) { out.close(); require(false); }
}
void Recorder::add(const Event& a) {
    if(!on()) return;
    out<<row(a,selection,base).dump()<<'\n'<<std::flush;
    if(!out) { out.close(); require(false); }
}
void Recorder::stop(Ms now) {
    if(!on()) return;
    out<<Json{{"type","end"},{"elapsed_ms",now-base}}.dump()<<'\n';
    out.close(); require(out.good());
}
void Timeline::add(const Event& e) {
    unsigned payload=0;
    if(e.ok() && e.indicators) {
        if(types.empty() || types.back().model!=e.model || types.back().calibrated!=e.calibrated || types.back().seed!=e.seed)
            types.push_back({e.model,e.calibrated,e.seed});
        payload=unsigned(types.size()-1);
    } else if(e.ok()) {
        payload=unsigned(states.size());
        State state{}; state.tanks=e.tanks;
        for(int i=0;i<Energy;i++) state.raw[i]=packed(e.values[i]);
        state.wep=packed(e.values[Wep]); state.flaps=packed(e.values[Flaps]);
        state.begin=unsigned(motors.size());
        for(const auto& [id,m]:e.engines) {
            Engine engine{}; engine.id=id;
            for(int i=0;i<MotorCount;i++) engine.readings[i]=packed(m[i]);
            motors.push_back(engine);
        }
        state.end=unsigned(motors.size());
        states.push_back(state);
    }
    events.push_back({e.t,payload,e.health,e.indicators});
}
Event Timeline::event(size_t i) const {
    const auto& index=events[i];
    Event result;
    result.t=index.t; result.health=index.health; result.indicators=index.indicators;
    if(!result.ok()) return result;
    if(index.indicators) {
        const auto& type=types[index.payload];
        result.seed=type.seed; result.model=type.model; result.calibrated=type.calibrated;
    } else {
        const auto& state=states[index.payload];
        result.tanks=state.tanks;
        for(int k=0;k<Energy;k++) result.values[k]=unpacked(state.raw[k]);
        result.values[Wep]=unpacked(state.wep); result.values[Flaps]=unpacked(state.flaps);
        for(unsigned j=state.begin;j<state.end;j++) {
            auto& m=result.engines[motors[j].id];
            for(int k=0;k<MotorCount;k++) m[k]=unpacked(motors[j].readings[k]);
        }
    }
    return result;
}
void Timeline::read(const fs::path& file,const std::atomic_bool* cancel) {
    *this={};
    std::ifstream in(file,std::ios::binary);
    require(in.good());
    S line;
    while(std::getline(in,line)) {
        if(cancel && cancel->load()) return;
        if(line.empty() || line=="\r") continue;
        auto j=Json::parse(line,nullptr,false);
        if(j.is_discarded() || !j.is_object()) {
            ++bad;
            if(in.peek()==EOF) truncated=true;
            continue;
        }
        try {
            const S& kind=j.at("type").get_ref<const S&>();
            if(kind!="snapshot" && kind!="invalid_response" && kind!="unavailable" && kind!="end") continue;
            const Ms t=j.at("elapsed_ms").get<Ms>(); require(t>=0 && t<=31536000000LL);
            if(kind=="end") { end=std::max(end,t); continue; }
            const S& path=j.at("endpoint").get_ref<const S&>();
            if(path!="/state" && path!="/indicators") continue;
            Event a;
            if(kind=="snapshot" && j.contains("data")) a=decode(t,path=="/indicators",j.at("data"));
            else {
                a.indicators=path=="/indicators"; a.t=t;
                a.health=kind=="unavailable"?Health::unavailable:Health::malformed;
            }
            add(a);
        } catch(const std::bad_alloc&) {throw;}
          catch(const std::exception&) { ++bad; }
        require(events.size()<=1500000);
    }
    require(!events.empty() && !in.bad());
    prepare(cancel);
}
void Timeline::prepare(const std::atomic_bool* cancel) {
    if(cancel && cancel->load()) return;
    auto earlier=[](const Index& a,const Index& b){return a.t<b.t;};
    if(!std::is_sorted(events.begin(),events.end(),earlier))
        std::stable_sort(events.begin(),events.end(),earlier);
    points.clear(); checkpoints.clear();
    points.reserve(std::count_if(events.begin(),events.end(),[](const Index& e){return !e.indicators;}));
    checkpoints.reserve(events.size()/checkpointStep+1);
    Flight f;
    for(size_t i=0;i<events.size();++i) {
        if(cancel && cancel->load()) return;
        if(i%checkpointStep==0) checkpoints.push_back(f);
        auto e=event(i);
        end=std::max(end,e.t);
        auto before=f.state;
        f.push(e);
        if(!e.indicators || before!=f.state)
            points.push_back({e.t,f.v,f.state==Status::Flying,before!=Status::Flying});
    }
}
void Timeline::advance(Flight& f,size_t& cursor,Ms time,const std::function<void(const Event&)>& step) const {
    while(cursor<events.size() && events[cursor].t<=time) {
        auto e=event(cursor++);
        f.push(e);
        if(step) step(e);
    }
    f.refreshWep(time);
}
void Timeline::seek(Flight& f,size_t& cursor,Ms time) const {
    auto next=std::upper_bound(events.begin(),events.end(),time,[](Ms t,const auto& e){return t<e.t;});
    const size_t count=size_t(next-events.begin());
    const size_t index=count?(count-1)/checkpointStep:0;
    cursor=index*checkpointStep;
    f=checkpoints.empty()?Flight{}:checkpoints[index];
    advance(f,cursor,time);
}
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
    const bool initial=cursor && (cursor>=events.size() || events[cursor].t>start || events[cursor].indicators);
    if(l.engines || rpm || power || eff) {
        if(initial) include(f.engines);
        for(size_t j=cursor;j<events.size() && events[j].t<=stop;++j)
            if(!events[j].indicators) include(event(j).engines);
    }
    // Expand each selected engine reading at its chosen position, once per engine.
    std::vector<std::pair<int,int>> ordered;
    for(int i:l.order) {
        const auto motor=motorFor(i);
        if(motor!=MotorCount) {
            for(auto col:columns) if(col.second==motor || (motor==Hp && col.second==propulsive)) ordered.push_back(col);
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
        S key=!id?spec[m].key:m==propulsive?"propulsive_power "+std::to_string(id)+", hp":engineKey(id,m);
        out<<",\""<<key<<"\"";
    }
    out<<"\r\n";
    auto cell=[&](Num n) { out<<','; if(n) out<<*n; };
    auto emit=[&](Ms t) {
        f.refreshWep(t);
        out<<t<<','<<(f.state==Status::Flying?1:0);
        for(auto [id,m]:ordered) {
            if(!id) { cell(f.v[m]); continue; }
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
