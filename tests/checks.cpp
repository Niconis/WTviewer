#include "codec.hpp"
#include "timeline.hpp"
#include "live.hpp"
#include "session.hpp"
#include <iostream>
#include <sstream>
#include <iomanip>
using namespace wt;
#define TEST(x) do{ if(!(x)) throw std::runtime_error("failed line " + std::to_string(__LINE__)+": " #x); ++tests; }while(false)
int tests=0;
static Layout all() {
    Layout l; l.full();
    return l;
}
static void writeSample(const fs::path& file, const Timeline& s) {
    Recorder r;
    r.start(file,0,all());
    for(size_t i=0;i<s.events.size();++i) r.add(s.event(i));
    r.stop(s.end);
}
static S contents(const fs::path& p) {
    std::ifstream in(p);
    return S(std::istreambuf_iterator<char>(in),{});
}
static Event plane(Ms t,const S& id="p-51h-5_na") {
    return decode(t,true,{{"valid",true},{"type",id}});
}
static Event throttle(Ms t,int pct,int rpm=3000,int fuel=120) {
    return decode(t,false,{{"valid",true},{"throttle 1, %",pct},{"RPM 1",rpm},
        {"power 1, hp",2100},{"Mfuel, kg",fuel},{"oil temp 1, C",70}});
}
// Feed measured equilibria through the same live path for every slider step.
static void checkOpenings(const S& model) {
    CoolingGuide g; g.configure(model);
    TEST(g.profile);
    auto limits=g.limits();
    if(!limits[0]) return;
    TEST(validLimits(limits));
    Engines motors;
    auto& m=motors[1];
    m[Throttle]=100; m[Rpm]=2500;
    m[Water]=limits[0]; m[Oil]=limits[1];
    Values v{}; v[IAS]=550; v[Alt]=350;
    for(int pct=0;pct<=100;++pct) {
        m[Radiator]=pct; m[OilRadiator]=100-pct;
        g.trends.clear();
        for(int t=0;t<=10000;t+=500) g.update(t,v,motors);
        TEST(v[Cooling] || v[OilCooling]);
        TEST(!v[Cooling] || v[Cooling]==pct);
        TEST(!v[OilCooling] || v[OilCooling]==100-pct);
        TEST(!g.insufficient);
    }
}
static void checkFuel() {
    Estimates estimate;
    Num left;
    // A constant 1 kg per 11.3 s alternates between one and two drops
    // inside a 20 s window. The estimate must still count down smoothly.
    for(int i=0;i<=1500;++i) {
        auto n=estimate.endurance(i*100,90-i/113);
        if(i<226 && n) throw std::runtime_error("partial fuel interval");
        if(left && (!n || std::abs(*left-*n-.1)>.0001)) throw std::runtime_error("fuel step");
        left=n;
    }
    TEST(left && std::abs(*left-(90*11.3-150))<.001);
    // Genuine increase in burn rate, then a refill and a long idle.
    for(int i=1;i<=2000;++i) {
        auto n=estimate.endurance(150000+i*100,77-i/50);
        if(!n || std::abs(*left-*n)>.701) throw std::runtime_error("unsmoothed change");
        left=n;
    }
    TEST(left && std::abs(*left-185)<1);
    TEST(!estimate.endurance(350100,120));
    TEST(!estimate.endurance(366000,119));
    TEST(estimate.endurance(380000,118)==1652);
    TEST(!estimate.endurance(420000,118));
    TEST(estimate.endurance(420100,0)==0);
    TEST(!estimate.endurance(420200,{}));
    TEST(!estimate.endurance(420300,150));
    TEST(!estimate.endurance(421000,125));
}
static void verifyFuel(const fs::path& file,const fs::path& temp) {
    Timeline tape; tape.read(file);
    Session journal; journal.init(temp/"viewer");
    journal.feed(mapStatus(0,{{"valid",true}}));
    for(size_t i=0;i<tape.events.size();++i) journal.feed(tape.event(i));
    journal.feed(mapStatus(tape.end+1,{{"valid",false}}));
    journal.feed(mapStatus(tape.end+501,{{"valid",false}}));
    TEST(journal.ready && !journal.recording() && !journal.writeError);
    Timeline recovered; recovered.read(journal.savePrevious());
    TEST(!recovered.bad && !recovered.truncated);
    std::vector<Num> recoveredRange;
    for(const auto& p:recovered.points) if(p.valid) recoveredRange.push_back(p.v[Range]);
    Layout l; l.order={Range};
    tape.csv(temp/"range.csv",0,tape.end,l);
    double largest=0; Num prev; size_t frames=0,matched=0;
    Flight f; size_t cursor=0;
    for(const auto& p:tape.points) {
        auto n=p.v[Range];
        if(p.valid) {
            TEST(matched<recoveredRange.size() && recoveredRange[matched]==n);
            ++matched;
        }
        if(n && prev) largest=std::max(largest,std::abs(*prev-*n));
        if(n) ++frames;
        prev=n;
        if(frames%101==0 && n) {
            tape.seek(f,cursor,p.t); TEST(f.v[Range]==n);
        }
    }
    TEST(!tape.bad && !tape.truncated && !tape.points.empty());
    TEST(matched==recoveredRange.size());
    TEST(largest<3.);
    std::cout<<"samples="<<tape.points.size()<<" estimates="<<frames<<" largest_step_s="<<largest
             <<" last_s="<<prev.value_or(-1)<<"\n";
}
static void checkJournal(const fs::path& temp) {
    auto root=temp/"viewer", cached=root/"cache"/"previous.jsonl";
    auto live=[](Ms t,int fuel=150) {
        auto e=throttle(t,110,3000,fuel);
        e.values[IAS]=300; e.values[Alt]=2150; e.values[TAS]=322; e.values[Flaps]=23;
        e.engines[1][Efficiency]=86; e.engines[1][Water]=97;
        return e;
    };
    auto map=[](Ms t,bool valid) {return mapStatus(t,{{"valid",valid}});};
    auto parked=decode(30,false,{{"valid",true},{"Mfuel0, kg",296},{"Mfuel, kg",0},
        {"IAS, km/h",0},{"TAS, km/h",0},{"power 1, hp",0},{"RPM 1",0},{"throttle 1, %",0}});
    TEST(parked.parkedPreview && mapStatus(0,Json{}).health==Health::malformed);
    TEST(mapStatus(0,{{"map_min",{0,0}},{"map_max",{1,1}}}).ok());
    {
        Session journal; journal.init(root);
        journal.feed(plane(0)); journal.feed(parked); journal.feed(map(100,false));
        TEST(journal.hangar && !journal.recording() && !journal.ready && !fs::exists(root));
        journal.feed(map(1000,true)); journal.feed(plane(1010)); journal.feed(live(1020));
        TEST(journal.recording() && !journal.ready && !journal.hangar);
        journal.feed(map(1500,false)); journal.feed(map(2000,true));
        TEST(journal.recording() && !journal.hangar);
        journal.feed(live(2050));
        journal.feed(decode(2100,false,{{"valid",false}}));
        for(Ms t=2200;t<10200;t+=500) journal.feed(map(t,true));
        TEST(journal.recording() && !journal.ready); // Respawn on the same map.
        journal.feed(plane(10200,"bf-109g-2")); journal.feed(live(10300));
        journal.tick(11800); journal.feed(live(12000)); // A genuine gap within a match.
        journal.feed(map(12100,false)); journal.feed(map(12600,false));
        TEST(journal.ready && journal.hangar && !journal.recording() && fs::exists(cached));
        Timeline first; first.read(cached);
        TEST(!first.bad && !first.truncated && first.end==10980 && first.event(0).model=="p-51h-5_na");
        TEST(first.event(first.events.size()-1).values[Flaps]==23 && first.event(first.events.size()-1).engines.at(1)[Efficiency]==86);
        TEST(std::any_of(first.events.begin(),first.events.end(),[](auto& e){return e.health==Health::unavailable;}));
        TEST(contents(cached).find("map_info")==S::npos && !fs::exists(root/"logs"));
    }
    Session journal; journal.init(root);
    TEST(journal.ready);
    S previous=contents(cached);
    journal.feed(map(20000,true)); journal.feed(plane(20010,"yak-3")); journal.feed(live(20020,100));
    TEST(journal.recording() && journal.ready && contents(cached)==previous);
    auto inProgress=journal.listLogs();
    TEST(inProgress.temporary==1 && inProgress.files.size()==1 && inProgress.files[0]==cached);
    journal.feed(live(20600,99)); journal.feed(map(20700,false)); journal.feed(map(21200,false));
    TEST(journal.ready && contents(cached)!=previous && contents(cached).find("yak-3")!=S::npos);
    TEST(!fs::exists(root/"logs"));
    // Failed permanent save retains the completed flight, even during the next one.
    journal.feed(map(22000,true)); journal.feed(plane(22010)); journal.feed(live(22020));
    std::ofstream(root/"logs")<<"occupied";
    bool failed=false; try {journal.savePrevious();} catch(...) {failed=true;}
    TEST(failed && journal.ready && fs::exists(cached) && journal.recording());
    fs::remove(root/"logs");
    auto saved=journal.savePrevious();
    TEST(saved.parent_path()==root/"logs" && saved.extension()==".jsonl" && saved.stem().string().size()==19);
    TEST(!journal.ready && !fs::exists(cached) && journal.recording());
    S permanent=contents(saved);
    TEST(permanent.find("yak-3")!=S::npos);
    journal.feed(live(22500)); journal.feed(map(23000,false)); journal.feed(map(23500,false));
    TEST(journal.ready && fs::exists(cached) && contents(saved)==permanent);
    TEST(contents(cached).find("p-51h-5_na")!=S::npos && !journal.writeError);
    journal.feed(map(24000,true)); journal.feed(plane(24100)); journal.feed(live(24200));
    auto current=root/"cache"/"current.jsonl.part";
    auto removed=journal.clearLogs(journal.listLogs());
    TEST(removed.removed==2 && !removed.failed && !removed.changed);
    TEST(!journal.ready && journal.recording() && fs::exists(current) && !fs::exists(saved));
    journal.feed(live(24700)); journal.feed(map(25000,false)); journal.feed(map(25500,false));
    TEST(journal.ready && fs::exists(cached));
    std::ofstream(current)<<"orphan";
    auto orphans=journal.listLogs();
    TEST(orphans.temporary==2 && journal.clearLogs(orphans).removed==2);
    TEST(!fs::exists(current) && !journal.ready);
    TEST(journal.clearLogs(journal.listLogs()).removed==0);
    // Endpoint fallback: an idle, fuelled aircraft on a map is not a preview.
    Session fallback; fallback.init(temp/"fallback");
    fallback.feed(map(0,true)); parked.t=10; fallback.feed(parked);
    TEST(!fallback.hangar && fallback.recording());
    fallback.feed(decode(3200,false,{{"valid",false}}));
    fallback.feed(decode(8300,false,{{"valid",false}}));
    TEST(fallback.ready && !fallback.recording());
    Session disconnected; disconnected.init(temp/"outage");
    disconnected.feed(live(0)); disconnected.tick(20000);
    TEST(!disconnected.ready && disconnected.recording());
    disconnected.tick(30000); TEST(disconnected.ready && !disconnected.recording());
}
static void checkCooling(const fs::path& temp) {
    Json raw={{"valid",true},{"IAS, km/h",500},{"H, m",1000},{"throttle 1, %",110},
        {"RPM 1",3000},{"power 1, hp",2100.2},{"water temp 1, C",113},{"oil temp 1, C",93},
        {"radiator 1, %",70},{"efficiency 1, %",87},{"flaps, %",27},{"manifold pressure 1, atm",3.0}};
    Flight f;
    auto s=decode(0,false,raw);
    f.push(s);
    TEST(!f.v[Cooling] && f.value(Flaps,true)==L"27" && f.value(PropEfficiency,false)==L"87");
    f.push(plane(1));
    TEST(f.cooling.linked() && f.v[Cooling] && !f.v[OilCooling]);
    TEST(f.cooling.target(false).find(L"主 113°C   油 93°C")!=W::npos);
    for(auto id:{"p-51h-5_na","bf-109g-2","j2m2"}) checkOpenings(id);
    auto stable=[&](double rate,int opening,Motor sensor=Water) {
        Flight g; g.push(plane(0));
        for(int i=0;i<=100;i++) {
            auto a=s; a.t=i*100;
            a.engines[1][Radiator]=opening;
            a.engines[1][sensor]=*s.engines.at(1)[sensor]+std::round((i-100)*.1*rate);
            g.push(a);
        }
        return g;
    };
    auto balance=stable(0,70);
    TEST(balance.value(Cooling,false)==L"联动 70%" && !balance.cooling.insufficient);
    auto wind=s; wind.t=10100; wind.engines[1][Hp]=0.; wind.engines[1][Magneto]=3.;
    balance.push(wind);
    TEST(balance.v[Cooling]==70 && balance.cooling.trends.at({1,Water}).size()>40);
    wind.t+=100; wind.engines[1][Magneto]=0.; balance.push(wind);
    TEST(!balance.v[Cooling] && balance.cooling.trends.empty());
    TEST(stable(.3,70).v[Cooling]>70 && stable(.3,70,Oil).v[Cooling]>70);
    auto cooling=stable(-.3,70);
    TEST(cooling.v[Cooling]==70); // Oil still needs 70% on a linked radiator.
    auto cold=s; cold.engines[1][Water]=80; cold.engines[1][Oil]=50;
    cold.engines[1][Manifold]=1.0; cold.engines[1][Throttle]=30;
    Flight glide; glide.push(plane(0)); glide.push(cold);
    TEST(glide.v[Cooling]<f.v[Cooling]);
    TEST(stable(0,0).v[Cooling]==0);
    auto saturated=stable(.5,100);
    TEST(saturated.v[Cooling]==100 && saturated.cooling.insufficient);
    auto dual=s;
    dual.engines[2]=dual.engines.at(1); dual.engines[2][Efficiency]=0;
    dual.engines[2][Radiator]=90;
    for(int i=0;i<120;++i) { dual.t=100+i*100; f.push(dual); }
    TEST(f.v[Cooling]==90 && f.value(PropEfficiency,true,2)==L"0");
    TEST(f.cooling.trends.at({1,Oil}).size()<=51);
    dual.engines[2][Rpm]=0; dual.t+=100; f.push(dual);
    TEST(f.v[Cooling]==70 && f.cooling.trends.size()==2);
    f.push(plane(13000,"bf-109g-2"));
    TEST(!f.cooling.linked() && f.cooling.trends.empty() && !f.v[Cooling]);
    raw["oil radiator 1, %"]=22; raw["oil temp 1, C"]=87;
    raw["water temp 1, C"]=97;raw["radiator 1, %"]=15;
    for(int i=0;i<=100;i++) f.push(decode(13000+i*100,false,raw));
    TEST(f.value(Cooling,true)==L"主 15%  油 22%");
    raw.erase("oil radiator 1, %"); raw["flaps, %"]=0;
    f.push(decode(23100,false,raw));
    TEST(f.v[OilCooling] && f.v[Cooling]==15 && f.value(Flaps,false)==L"0");
    raw.erase("oil temp 1, C"); raw["efficiency 1, %"]=7891; raw["flaps, %"]=-2;
    f.push(decode(23200,false,raw));
    TEST(!f.v[OilCooling] && f.value(Cooling,false)==L"主 15%  油 —");
    TEST(f.value(PropEfficiency,false)==L"—" && !f.v[Flaps]);
    f.push(decode(23300,false,{{"valid",false}}));
    TEST(!f.v[Cooling] && f.cooling.trends.empty());
    f.push(plane(23500,"p51h")); f.push(decode(23600,false,raw));
    TEST(f.cooling.linked() && !f.v[Cooling]);
    f.push(plane(23700,"p51h-unknown"));
    TEST(!f.cooling.profile);
    Layout l; l.order={PropEfficiency,Cooling,Flaps};
    auto calibrated=plane(0); calibrated.calibrated={108,90};
    auto event=decode(0,true,row(calibrated,l,0).at("data"));
    TEST(event.calibrated==calibrated.calibrated);
    Flight custom; custom.push(event); custom.push(s);
    TEST(custom.cooling.limits()==event.calibrated && custom.v[Cooling]);
    auto higher=custom.v[Cooling];
    custom.push(plane(1));
    TEST(custom.v[Cooling]<higher && !validLimits(custom.cooling.calibrated));
    auto data=row(s,l,0).at("data");
    TEST(data.at("efficiency 1, %")==87 && data.at("flaps, %")==27 && data.at("radiator 1, %")==70);
    TEST(data.at("manifold pressure 1, atm")==3 && data.at("H, m")==1000);
    Layout flaps; flaps.order={Flaps};
    TEST(row(s,flaps,0).at("data").size()==2);
    Recorder r; r.start(temp/"cool.jsonl",0,l); r.add(plane(0));
    for(int i=0;i<=1100;i++){s.t=i*100;r.add(s);}
    r.stop(s.t); Timeline tape; tape.read(temp/"cool.jsonl");
    size_t cursor=0; tape.seek(f,cursor,s.t);
    TEST(f.v[Cooling]==70 && tape.checkpoints.size()==2);
    tape.csv(temp/"cool.csv",s.t-100,s.t,l);
    TEST(contents(temp/"cool.csv")=="elapsed_ms,valid,\"efficiency 1, %\",\"recommended_radiator_pct\","
        "\"recommended_oil_radiator_pct\",\"flaps, %\"\n109900,1,87,70,,27\n110000,1,87,70,,27\n");
}
static void checkIndexedFuel(const fs::path& temp) {
    // C-2b trial: /indicators returns valid:false, only the two main
    // engines are exposed. Their manifold and efficiency are placeholders.
    Flight f;
    Timeline log;
    Layout both; both.order={Wep,Boost};
    const auto path=temp/"indexed.jsonl";
    Recorder r; r.start(path,0,both);
    for(int i=0;i<=10;++i) {
        auto e=decode(1000*i,false,{{"valid",true},{"Mfuel0, kg",833},{"Mfuel, kg",417-i},
            {"Mfuel0 1, kg",1700},{"Mfuel 1, kg",i<5?947-i*10:895},
            {"throttle 1, %",110},{"RPM 1",i?9549:8700},{"power 1, hp",0},{"RPM 2",9549},
            {"thrust 1, kgs",620},{"efficiency 1, %",0},{"manifold pressure 1, atm",1}});
        auto invalid=decode(e.t+1,true,{{"valid",false}});
        r.add(e); r.add(invalid); f.push(e); f.push(invalid);
        TEST(f.model=="me-262c-2b" && f.inferred && !f.timeout(e.t+1000,true));
        if(i>=5) TEST(f.value(Boost,false)==L"01:26" && f.v[Wep]==417-i);
    }
    r.stop(11000);
    log.read(path); size_t cursor=0;
    log.seek(f,cursor,8500); TEST(f.v[Wep]==409 && f.value(Boost,false)==L"01:26");
    log.csv(temp/"dual.csv",8500,8700,both);
    TEST(contents(temp/"dual.csv").find("8500,1,409,86.19")!=S::npos);
    Layout boost; boost.order={Boost};
    log.csv(temp/"only.csv",8500,8700,boost);
    TEST(contents(temp/"only.csv").find("elapsed_ms,valid,\"boost_remaining_s\"\n8500,1,86.19")!=S::npos);
    auto e=log.event(0); e.t=9000; e.tanks.mass=0; f.push(e);
    TEST(f.v[Boost]==0 && f.model=="me-262c-2b");
    e.t+=10; e.engines[2][Rpm]=8500; e.tanks.mass=1191; f.push(e);
    TEST(f.value(Boost,false)==L"01:55" && f.model=="me-262c-2b");
    f.push(plane(9100,"me-262c-1a"));
    TEST(f.model=="me-262c-1a" && f.v[Boost]==1191./9 && !f.inferred);
    f.push(decode(9200,false,{{"valid",false}}));
    f={}; e.tanks.mainCapacity=2500; f.push(e); TEST(f.model.empty() && !f.v[Boost]);
    std::atomic_bool cancel{true};
    Timeline cancelled; cancelled.read(path,&cancel); TEST(cancelled.events.empty());
}
static void checkJetTimers(const fs::path& temp) {
    Flight f;
    f.push(plane(0,"AV_8B_PLUS_ITALY"));
    f.push(throttle(0,110));
    TEST(f.value(Wep,false)==L"01:35");
    f.push(throttle(10000,100));
    f.push(throttle(20000,110));
    TEST(std::abs(*f.v[Wep]-(227/2.4-10))<1.e-6);
    f.push(plane(21000,"harrier_frs1_early"));
    f.push(throttle(21000,100));
    TEST(f.value(Wep,false)==L"01:33");

    // Main throttle is independent of both rocket channels. Positive thrust
    // overrides zero RPM and a measured zero overrides an open throttle.
    f.push(plane(22000,"me-262c-2b"));
    f.push(throttle(22000,110));
    TEST(!f.v[Boost]);
    auto state=decode(23000,false,{{"valid",true},{"throttle 1, %",110},{"throttle 2, %",110},
        {"throttle 3, %",100},{"thrust 3, kgs",1200},{"RPM 3",0},{"thrust 4, kgs",0},{"Mfuel, kg",800}});
    f.push(state);
    TEST(f.value(Boost,false)==L"02:44" && W(spec[Boost].code)==L"剩余助推");
    state.t+=10000; state.engines[4][Thrust]=1200; f.push(state);
    TEST(f.value(Boost,false)==L"02:39");
    state.t+=5000; state.engines[3][Thrust]=state.engines[4][Thrust]=0; f.push(state);
    state.t+=30000; f.push(state);
    TEST(f.value(Boost,false)==L"02:34");
    state.t+=100; state.values[Fuel]=810; f.push(state);
    TEST(f.value(Boost,false)==L"02:44");

    Layout l; l.order={Boost};
    const auto data=row(state,l,0).at("data");
    TEST(data.at("thrust 3, kgs")==0 && !data.contains("power 1, hp"));
    Timeline log;
    log.add(plane(0,"kitsuka"));
    log.add(decode(0,false,{{"valid",true},{"thrust 3, kgs",500}}));
    log.add(throttle(1000,0));
    log.add(throttle(8000,0));
    log.prepare();
    size_t cursor=0;
    log.seek(f,cursor,8000); TEST(f.v[Boost]==0);
    log.seek(f,cursor,3000); TEST(f.value(Boost,false)==L"00:03");
    auto mid=plane(3000,"kitsuka");
    mid.seed=f.wep.snapshot(3000);
    Flight copy;
    copy.push(decode(3000,true,row(mid,l,0).at("data")));
    copy.push(throttle(3000,0));
    TEST(copy.v[Boost]==f.v[Boost]);
    log.csv(temp/"jato.csv",3000,3100,l);
    TEST(contents(temp/"jato.csv").find("3000,1,2.9322")!=S::npos);

    f={}; f.push(plane(0,"mirage_3s_c70_switzerland"));
    auto mixed=decode(0,false,{{"valid",true},{"thrust 2, kgs",1000},{"throttle 3, %",100}});
    f.push(mixed); TEST(f.v[Boost]==15);
    auto id=plane(10000,f.model);
    id.seed=f.wep.snapshot(10000);
    Timeline resumed;
    resumed.add(decode(10000,true,row(id,l,0).at("data")));
    mixed.t=10000; mixed.engines.erase(3); resumed.add(mixed);
    mixed.t=16000; mixed.engines[2][Thrust]=0; resumed.add(mixed);
    resumed.prepare();
    resumed.seek(f,cursor,12000); TEST(f.v[Boost]==3);
    resumed.seek(f,cursor,16000); TEST(f.v[Boost]==104);

    l.order={Wep};
    f={}; f.push(plane(0,"f_16c_block_50"));
    for(int i=0;i<=5;i++) {
        auto e=decode(1000*i,false,{{"valid",true},{"throttle 1, %",110},{"thrust 1, kgs",7000},{"Mfuel, kg",500-5*i}});
        f.push(decode(e.t,false,row(e,l,0).at("data")));
        if(i<4) TEST(!f.v[Wep]);
    }
    TEST(f.v[Wep]==95);
    auto dry=throttle(6000,85,6000,470);
    dry.engines[1][Hp]=0; dry.engines[1][Thrust]=2000; f.push(dry); TEST(f.v[Wep]==94);
    dry.t+=1000; dry.values[Fuel]=510; f.push(dry); TEST(!f.v[Wep]);
    f.push(plane(7100,"p-51d-30"));
    for(int i=0;i<7;++i) {
        auto prop=throttle(7100+1000*i,110,2400,100-i);
        prop.engines[1][Thrust]=420;
        prop.engines[1][Efficiency]=80;
        TEST(!row(prop,l,0).at("data").contains("thrust 1, kgs"));
        f.push(prop);
        TEST(!f.v[Wep]);
    }
    f.push(plane(14000,"me-163b"));
    f.push(throttle(14000,100,0,450)); TEST(f.v[Wep]==100);
    f.push(plane(15000,"me-262c-2b_other"));
    f.push(state); TEST(!f.v[Wep]);
}
static void checkWiki() {
    const auto* jet=wikiPerformance("meteor_fmk8_reaper");
    TEST(jet && jet->speedKmh==962 && jet->speedAltitudeM==100 && jet->ceilingM==12500);
    TEST(jet->turnSeconds==23 && jet->negativeG==-5 && jet->positiveG==11);
    auto metric=jet->readings(false),us=jet->readings(true);
    TEST(metric[0]==L"962 km/h" && metric[1]==L"100 m" && metric[2]==L"12500 m");
    TEST(us[0]==L"519 kt" && us[1]==L"328 ft" && us[2]==L"41010 ft");
    TEST(us[3]==L"23 s" && us[4]==L"≈ -5 / +11");
    const auto* prop=wikiPerformance("P51H");
    TEST(prop && prop==wikiPerformance("p-51h-5_na") && prop->speedKmh==776 && prop->speedAltitudeM==7000);
    const auto* modern=wikiPerformance("f_16c_block_50");
    TEST(modern && modern->readings(false)[3]==L"19.5 s");
    const auto* heli=wikiPerformance("ab_205a_1");
    TEST(heli && heli->readings(false)[1]==L"0 m" && heli->readings(false)[3]==L"—" && heli->readings(false)[4]==L"—");
    const auto* scout=wikiPerformance("o3u_1");
    TEST(scout && scout->readings(false)[4]==L"—");
    const auto* single=wikiPerformance("a2d");
    TEST(single && single->speedKmh==796);
    TEST(!wikiPerformance("") && !wikiPerformance("meteor_fmk8_reaper_unknown"));
}

static void checkWeightRatios(const fs::path& temp) {
    Layout l; l.order={ThrustWeight};
    auto piston=decode(10,false,{{"valid",true},{"power 1, hp",2000},{"Mfuel, kg",613}});
    auto recorded=[&](const Event& e){return decode(e.t,false,row(e,l,0).at("data"));};
    Flight f;
    f.push(recorded(piston));
    TEST(!f.v[ThrustWeight]);
    auto id=plane(20,"p-51h-5_na");
    f.push(id);
    TEST(W(f.field(ThrustWeight).label)==L"功重比" && f.fieldUnit(ThrustWeight,false)==L"hp/kg");
    TEST(f.value(ThrustWeight,false)==L"0.500" && f.value(ThrustWeight,true)==L"0.227");
    TEST(f.fieldUnit(ThrustWeight,true)==L"hp/lb");
    auto off=piston; off.t=25; off.engines[1][Hp]=0; off.engines[1][Thrust]=600;
    f.push(off); TEST(f.v[ThrustWeight]==0);
    off.engines[1][Hp].reset(); f.push(off); TEST(!f.v[ThrustWeight]);
    f.push(plane(30,"f-82e"));
    auto twin=piston; twin.t=40; twin.values[Fuel]=730; f.push(twin);
    TEST(!f.v[ThrustWeight]);
    twin.engines[2][Hp]=1200; f.push(recorded(twin));
    TEST(f.v[ThrustWeight]==.4);
    auto mixedId=plane(50,"fr_1_fireball");
    f.push(mixedId);
    TEST(!f.v[ThrustWeight] && W(f.field(ThrustWeight).code)==L"推重比");
    auto mixed=decode(60,false,{{"valid",true},{"Mfuel, kg",150},{"TAS, km/h",360},
        {"power 1, hp",1000},{"efficiency 1, %",80},{"thrust 2, kgs",800},{"power 2, hp",0}});
    f.push(recorded(mixed));
    TEST(std::abs(*f.v[ThrustWeight]-(800+800*745.69987158/980.665)/4000)<1e-10);
    TEST(f.fieldUnit(ThrustWeight,false).empty() && f.value(ThrustWeight,true)==L"0.352");
    auto placeholder=mixed; placeholder.engines[1][Thrust]=0; f.push(placeholder);
    TEST(f.value(ThrustWeight,false)==L"0.352");
    auto stationary=mixed; stationary.values[TAS]=0; f.push(stationary); TEST(!f.v[ThrustWeight]);
    stationary.engines[1][Thrust]=400; stationary.t=70; f.push(recorded(stationary));
    TEST(f.v[ThrustWeight]==.3);
    auto partial=mixed; partial.engines[1][Efficiency].reset(); f.push(partial); TEST(!f.v[ThrustWeight]);
    partial=mixed; partial.engines.erase(2); f.push(partial); TEST(!f.v[ThrustWeight]);
    f.push(plane(80,"me-262c-1a"));
    auto boost=decode(90,false,{{"valid",true},{"Mfuel, kg",505},{"Mfuel 1, kg",500},
        {"thrust 1, kgs",900},{"thrust 2, kgs",900},{"thrust 3, kgs",1200}});
    f.push(recorded(boost));
    TEST(f.v[ThrustWeight]==.5 && !usesPowerWeight(f.model));
    f.push(plane(100,"me_264"));
    auto heavy=decode(110,false,{{"valid",true},{"Mfuel, kg",850}});
    for(int i=1;i<=4;++i) heavy.engines[i][Thrust]=550;
    f.push(recorded(heavy));
    TEST(f.v[ThrustWeight]==.1 && !usesPowerWeight(f.model));
    Timeline log;
    for(auto e:{recorded(piston),id,mixedId,recorded(mixed),recorded(stationary)}) log.add(e);
    log.prepare();
    size_t cursor=0;
    log.seek(f,cursor,60); TEST(f.value(ThrustWeight,false)==L"0.352");
    log.seek(f,cursor,20); TEST(f.v[ThrustWeight]==.5 && usesPowerWeight(f.model));
    auto file=temp/"ratios.csv";
    log.csv(file,0,70,l);
    auto data=contents(file);
    TEST(data.find("\"thrust_to_weight\",\"power_to_weight_hp_per_kg\"")!=S::npos);
    TEST(data.find("20,1,,0.5\n")!=S::npos && data.find("70,1,0.3,\n")!=S::npos);
    log.csv(file,20,40,l);
    TEST(contents(file)=="elapsed_ms,valid,\"power_to_weight_hp_per_kg\"\n20,1,0.5\n");
}

static void checkPropulsion(const fs::path& temp) {
    auto twin=decode(10,false,{{"valid",true},{"thrust 1, kgs",1000},{"power 1, hp",0},
        {"thrust 2, kgs",5000},{"efficiency 1, %",0},{"TAS, km/h",360},{"Mfuel, kg",480}});
    Flight f;
    f.push(twin);
    TEST(f.value(PropEfficiency,false,1)==L"—");
    TEST(!f.v[ThrustWeight] && f.value(EnginePower,false,1)==L"1315.1");
    TEST(f.value(EnginePower,true,2)==L"6575.5" && f.engines.at(1)[Hp]==0);
    auto id=plane(20,"a-10a_early");
    f.push(id);
    TEST(f.value(ThrustWeight,true)==L"0.500");
    Layout l; l.order={ThrustWeight,EnginePower};
    auto replay=decode(10,false,row(twin,l,0).at("data"));
    Timeline tape; tape.add(replay); tape.add(id); tape.prepare();
    size_t cursor=0;
    tape.seek(f,cursor,20);
    TEST(f.v[ThrustWeight]==.5 && f.value(EnginePower,false,2)==L"6575.5");
    auto file=temp/"propulsion.csv";
    tape.csv(file,0,20,l);
    TEST(contents(file).find("thrust_to_weight\",\"propulsive_power 1, hp\"")!=S::npos);
    TEST(contents(file).find("20,1,0.5,1315.09")!=S::npos);
    l.order={ThrustWeight};
    twin.values[TAS]=0; twin.t=30; f.push(twin);
    TEST(f.value(EnginePower,false)==L"0" && f.v[ThrustWeight]==.5);
    twin.tanks.mass=500; twin.t=40;
    f.push(decode(40,false,row(twin,l,0).at("data")));
    TEST(f.v[ThrustWeight]==6000./12500);
    twin.engines.erase(2); twin.values[TAS].reset(); twin.t=50; f.push(twin);
    TEST(!f.v[ThrustWeight] && f.value(EnginePower,false)==L"—");
    f={}; f.push(plane(0,"wyvern_s4"));
    twin.tanks={}; twin.values[TAS]=360; twin.values[Fuel]=495; f.push(twin);
    TEST(f.v[ThrustWeight]==.125 && f.value(EnginePower,false)==L"1315.1");
    twin.engines[1][Hp]=3000; f.push(twin);
    TEST(f.value(EnginePower,false)==L"3000.0");
    twin.engines[1][Hp]=0; twin.engines[1][Magneto]=0; f.push(twin);
    TEST(f.value(EnginePower,false)==L"0");
    l.order={ThrustWeight,Wep};
    auto prop=decode(60,false,row(twin,l,0).at("data"));
    TEST(prop.engines.at(1)[Thrust]==1000 && !jetMotor(prop.engines.at(1)));
    twin.values[Fuel].reset(); f.push(twin); TEST(!f.v[ThrustWeight]);
}

static void checkPowerAndWep(const fs::path& temp) {
    Flight f;
    f.push(throttle(0,110));
    TEST(!f.v[Wep] && f.value(EngineRpm,false)==L"3000");
    TEST(f.value(EnginePower,false)==L"2100.0" && f.value(EnginePower,true)==L"2100.0");
    f.push(plane(30));
    TEST(f.value(Wep,false)==L"08:33");
    f.push(throttle(10100,100));
    TEST(std::abs(f.v[Wep].value()-(39/.076-10.1))<1.e-6);
    f.push(plane(11000));
    f.push(throttle(30000,110));
    TEST(f.value(Wep,true)==L"08:23");
    f.push(throttle(35000,110,0));
    f.push(throttle(39000,110));
    TEST(f.value(Wep,false)==L"08:18");
    f.push(decode(40000,false,{{"valid",true}}));
    TEST(!f.v[Wep] && f.value(EngineRpm,false)==L"—");
    f.push(throttle(50000,110));
    TEST(f.value(Wep,false)==L"08:17");
    Event gap; gap.t=50100; gap.health=Health::unavailable; f.push(gap);
    TEST(!f.v[Wep] && f.state==Status::Lost);
    f.push(throttle(61000,110));
    TEST(f.value(Wep,false)==L"08:17");
    f.push(throttle(600000,110));
    TEST(f.v[Wep]==0 && f.value(Wep,false)==L"00:00");
    f.push(throttle(605000,100,2800,125));
    TEST(f.value(Wep,false)==L"08:33");
    f.push(throttle(606000,110,3000,124)); f.push(throttle(620000,110,3000,120));
    f.push(decode(621000,false,{{"valid",false}}));
    TEST(!f.v[Wep]);
    f.push(throttle(622000,110));
    TEST(f.value(Wep,false)==L"08:33");
    f.push(plane(623000,"p-51d-30"));
    TEST(f.state==Status::Waiting && !f.v[Wep]);
    f.push(throttle(623100,110)); TEST(!f.v[Wep]);
    f.push(plane(624000,"P51H")); f.push(throttle(624100,100));
    TEST(f.value(Wep,false)==L"08:33");
    f.push(plane(625000,"bf-109k-4")); f.push(throttle(625100,100));
    TEST(f.value(Wep,false)==L"21:00");
    f.push(plane(626000,"f-82e"));
    Event twin=throttle(626100,110);
    twin.engines[2]={100,2400,72,90,1234.5};
    f.push(twin); twin.t+=2000; f.push(twin);
    TEST(f.value(Wep,false)==L"11:59");
    twin.engines[2][Throttle]=110; f.push(twin); twin.t+=2000; f.push(twin);
    TEST(f.value(Wep,false)==L"11:57");
    TEST(f.value(EngineRpm,true,1)==L"3000" && f.value(EngineRpm,false,2)==L"2400");
    TEST(f.value(EngineRpm,false,3)==L"—");
    TEST(f.value(EnginePower,false,2)==L"1234.5" && f.value(EnginePower,true,3)==L"—");
    Flight partial;
    partial.push(decode(0,false,{{"valid",true},{"RPM 1",0},{"power 1, hp",0},{"RPM 2",2800},
        {"power 2, kW",1500},{"power 3, hp",432.1},{"power 4, hp","bad"},{"RPM throttle 4, %",99}}));
    TEST(partial.engines.size()==3 && partial.value(EngineRpm,true,1)==L"0" && partial.value(EnginePower,false,1)==L"0");
    TEST(partial.value(EnginePower,true,2)==L"—" && partial.value(EngineRpm,false,3)==L"—");
    TEST(partial.value(EnginePower,true,3)==L"432.1" && partial.value(EngineRpm,false,2)==L"2800");
    Layout rpm; rpm.order={EngineRpm};
    auto data=row(twin,rpm,0).at("data");
    TEST(data.size()==3 && data.at("RPM 1")==3000 && data.at("RPM 2")==2400);
    Layout power; power.order={EnginePower};
    data=row(twin,power,0).at("data");
    TEST(data.size()==3 && data.at("power 1, hp")==2100 && data.at("power 2, hp")==1234.5);
    auto roundTrip=decode(100,false,data);
    TEST(roundTrip.engines.at(2)[Hp]==1234.5 && !roundTrip.engines.at(1)[Rpm]);
    Layout wep; wep.order={Wep};
    data=row(twin,wep,0).at("data");
    TEST(data.at("throttle 2, %")==110 && data.at("Mfuel, kg")==120 && !data.contains("oil temp 1, C"));
    Timeline twinLog; twinLog.add(plane(0,"f-82e")); twinLog.add(twin); twinLog.prepare();
    auto csv=temp/"rpm.csv";
    twinLog.csv(csv,0,twin.t,rpm);
    TEST(contents(csv)=="elapsed_ms,valid,\"RPM 1\",\"RPM 2\"\n630100,1,3000,2400\n");
    power.order.push_back(EngineRpm);
    twinLog.csv(csv,0,twin.t,power);
    TEST(contents(csv)=="elapsed_ms,valid,\"power 1, hp\",\"power 2, hp\",\"RPM 1\",\"RPM 2\"\n630100,1,2100,1234.5,3000,2400\n");
    twinLog.csv(csv,0,twin.t,all());
    auto text=contents(csv);
    TEST(text.find("RPM 1")==text.rfind("RPM 1") && text.find("wep_remaining_s")!=S::npos);
    TEST(text.find("power 1, hp")!=S::npos && text.find("power 1, hp")==text.rfind("power 1, hp"));
    TEST(text.find("IAS, km/h")==S::npos && text.find("TAS, km/h")==S::npos);
    Timeline lateId;
    lateId.add(throttle(100,110)); lateId.add(plane(400,"f-80")); lateId.prepare();
    lateId.csv(csv,0,400,wep);
    TEST(contents(csv).find("400,1,99.7\n")!=S::npos);

    // Recording starts 53 seconds into a flight. Seek across several indexes
    // in both directions, then export from the middle of a held state.
    Recorder r;
    auto path=temp/"wep.jsonl";
    r.start(path,53000,wep);
    r.add(plane(53000));
    auto first=throttle(53000,110);
    first.values[Wep]=460;
    r.add(first);
    for(int i=1;i<=2500;++i) r.add(throttle(53000+i*100,i>=300 && i<500?100:110));
    r.stop(305000);
    Timeline tape; tape.read(path);
    TEST(tape.bad==0 && tape.checkpoints.size()>=3);
    for(Ms t:{0LL,23000LL,35000LL,50000LL,140000LL,249000LL,250500LL,200000LL,1000LL}) {
        Flight linear; size_t forward=0,cursor=0;
        tape.advance(linear,forward,t); tape.seek(f,cursor,t);
        TEST(f.v==linear.v && forward==cursor);
        double used=(t-std::clamp(t-30000,0LL,20000LL))/1000.;
        TEST(std::abs(f.v[Wep].value()-(460-used))<1.e-6);
    }
    tape.csv(csv,250500,252000,wep);
    TEST(contents(csv)=="elapsed_ms,valid,\"wep_remaining_s\"\n250500,1,229.5\n");
    Layout sep; sep.order={Rate};
    auto e=decode(0,false,{{"valid",true},{"TAS, km/h",360},{"H, m",1000},{"IAS, km/h",345}});
    auto saved=row(e,sep,0).at("data");
    TEST(saved.size()==3 && saved.at("TAS, km/h")==360 && saved.at("H, m")==1000);
    Flight test;
    test.push(e); e.t=2000; e.values[TAS]=324.; test.push(e);
    TEST(std::abs(test.v[Rate].value()+1900./(4*9.80665))<1.e-6);
}
// Compare a continuous P-51H WEP run from Trace8111 against elapsed time,
// then check RPM, hp and the timer exported from a HUD-only recording.
static void verifyWep(const fs::path& path,const fs::path& dir) {
    Timeline source; source.read(path);
    TEST(source.bad==0 && !source.truncated && source.end>=20000);
    fs::create_directories(dir);
    Layout l; l.order={Wep,EngineRpm,EnginePower};
    Recorder r;
    r.start(dir/"wep.jsonl",0,l);
    for(size_t i=0;i<source.events.size();++i) r.add(source.event(i));
    r.stop(source.end);
    Timeline copy; copy.read(dir/"wep.jsonl");
    copy.csv(dir/"wep.csv",0,source.end,l);
    std::ifstream csv(dir/"wep.csv");
    S line;
    std::getline(csv,line); TEST(line=="elapsed_ms,valid,\"wep_remaining_s\",\"RPM 1\",\"power 1, hp\"");
    Flight f;
    size_t cursor=0,frames=0;
    Ms start=-1;
    for(size_t i=0;i<source.events.size();++i) {
        const auto e=source.event(i);
        TEST(e.ok());
        if(e.indicators) { TEST(e.model=="p-51h-5_na"); continue; }
        if(start<0) start=e.t;
        const auto& engine=e.engines.at(1);
        TEST(engine[Throttle]>100 && engine[Rpm]>0);
        const double expected=std::max(0.,39/.076-double(e.t-start)/1000.);
        copy.seek(f,cursor,e.t);
        TEST(std::abs(f.v[Wep].value()-expected)<1.e-6);
        TEST(f.value(EngineRpm,false)==fixed(engine[Rpm].value()));
        const double hp=engine[Hp].value();
        TEST(f.engines.at(1)[Hp]==hp && f.value(EnginePower,false)==(hp==0?L"0":fixed(hp,1)));
        std::ostringstream record;
        record<<std::setprecision(12)<<e.t<<",1,"<<expected<<','<<engine[Rpm].value()<<','<<engine[Hp].value();
        TEST(std::getline(csv,line) && line==record.str());
        ++frames;
    }
    TEST(frames>0 && !std::getline(csv,line));
    std::cout<<"WEP frames="<<frames<<" elapsed_ms="<<f.lastState-start
             <<" remaining_s="<<f.v[Wep].value()<<"\n";
}
void verify(const fs::path& path,const fs::path& dir) {
    Timeline s; s.read(path);
    TEST(!s.truncated && s.bad==0);
    TEST(s.end>=300000);
    fs::create_directories(dir);
    auto clean=dir/"flight.jsonl"; auto csv=dir/"flight.csv";
    writeSample(clean,s); Timeline copy; copy.read(clean);
    Layout baseline; baseline.order={IAS,Alt,Climb,Load,Fuel};
    copy.csv(csv,0,s.end,baseline);
    TEST(copy.end==s.end && copy.events.size()==s.events.size());
    auto exported=contents(csv);
    TEST(exported.find("throttle")==S::npos && exported.find("type")==S::npos);
    std::cout<<"duration_ms="<<s.end<<" events="<<s.events.size()<<" log_bytes="<<fs::file_size(clean)<<"\n";
    for(size_t i:{size_t(0),s.points.size()/2,s.points.size()-1}) {
        const auto& p=s.points[i]; Flight f; size_t cursor;
        copy.seek(f,cursor,p.t);
        TEST(p.valid && f.state==Status::Flying);
        std::ostringstream out;
        out<<std::setprecision(12)<<p.t<<",1";
        for(int j=0;j<=Fuel;++j) {
            TEST(p.v[j] && p.v[j]==f.v[j]);
            out<<','<<*p.v[j];
        }
        TEST(exported.find("\n"+out.str()+"\n")!=S::npos);
        std::cout<<"matched "<<out.str()<<"\n";
    }
}
static void verifyCooling(const fs::path& path,const fs::path& dir) {
    Timeline source; source.read(path);
    TEST(!source.bad && !source.truncated && source.end>10000);
    Layout l; l.order={PropEfficiency,Cooling,Flaps};
    fs::create_directories(dir);
    Recorder r; r.start(dir/"cool.jsonl",0,l);
    for(size_t i=0;i<source.events.size();++i) r.add(source.event(i));
    r.stop(source.end);
    Timeline copy; copy.read(dir/"cool.jsonl");
    copy.csv(dir/"cool.csv",0,copy.end,l);
    Flight live,seek;
    size_t cursor=0,frames=0,eff=0,main=0,oil=0;
    for(size_t i=0;i<source.events.size();++i) {
        const auto e=source.event(i);
        live.push(e);
        if(e.indicators || !e.ok()) continue;
        TEST(live.v[Flaps] && *live.v[Flaps]>=0 && *live.v[Flaps]<=100);
        if(live.engines.at(1)[Efficiency]) ++eff;
        if(!live.model.empty() && live.engines.at(1)[Rpm]>0 && live.engines.at(1)[Magneto]!=0) {
            TEST(live.v[Cooling] && live.v[Cooling]>=0 && live.v[Cooling]<=100);
            TEST(live.cooling.linked()?!live.v[OilCooling]:
                (live.v[OilCooling] && live.v[OilCooling]>=0 && live.v[OilCooling]<=100));
        }
        main+=live.v[Cooling].has_value();
        oil+=live.v[OilCooling].has_value();
        if(++frames%23==0) {
            copy.seek(seek,cursor,e.t);
            TEST(seek.v[Cooling]==live.v[Cooling] && seek.v[OilCooling]==live.v[OilCooling]);
            TEST(seek.v[Flaps]==live.v[Flaps] && seek.engines.at(1)[Efficiency]==live.engines.at(1)[Efficiency]);
        }
    }
    TEST(main>0 && eff>0);
    std::cout<<live.previousModel<<" frames="<<frames<<" eff="<<eff<<" main="<<main<<" oil="<<oil<<"\n";
}
static void checkReplayStorage() {
    Event e;
    e.health=Health::online;
    e.values[IAS]=-0.;
    e.values[Alt]=-1.;
    e.values[Climb]=252.;
    e.values[Load]=253.;
    e.values[Wep]=std::nextafter(1.,2.);
    e.values[Flaps]=0.;
    e.tanks={-1.,0.,252.,253.,0.125};
    for(int id=1;id<=128;++id) {
        auto& m=e.engines[id];
        m[Rpm]=id*100.;
        m[Hp]=id+0.123456789;
        m[Oil]=0.;
    }
    Timeline tape;
    for(int i=63;i>=0;--i) {
        e.t=i*100;
        e.values[Fuel]=i+.25;
        tape.add(e);
    }
    tape.prepare();
    for(size_t i=0;i<tape.events.size();++i) {
        auto a=tape.event(i);
        e.values[Fuel]=double(i)+.25;
        TEST(a.t==Ms(i)*100 && a.values==e.values && std::signbit(*a.values[IAS]));
        TEST(a.engines==e.engines);
        TEST(a.tanks.mainCapacity==-1 && a.tanks.capacity==0 && a.tanks.mass==252 &&
             a.tanks.second==253 && a.tanks.third==.125);
    }
}

int main(int argc,char** argv) try {
    fs::path temp=fs::temp_directory_path()/("wt-check-"+stamp());
    fs::create_directories(temp);
    if(argc>2 && S(argv[1])=="--verify") {
        verify(argv[2],argc>3?fs::path(argv[3]):temp);
    } else if(argc>2 && S(argv[1])=="--verify-fuel") {
        verifyFuel(argv[2],temp);
    } else if(argc>2 && S(argv[1])=="--verify-cooling") {
        verifyCooling(argv[2],argc>3?fs::path(argv[3]):temp);
    } else if(argc>2 && S(argv[1])=="--verify-models") {
        std::ifstream in(argv[2]); S name; int count=0;
        while(in>>name) { checkOpenings(name); ++count; }
        TEST(count>0);
        std::cout<<count<<" aircraft IDs checked\n";
    } else if(argc>2 && S(argv[1])=="--verify-wep") {
        verifyWep(argv[2],argc>3?fs::path(argv[3]):temp);
    } else if(argc>2 && S(argv[1])=="--samples") {
        fs::create_directories(argv[2]);
        for(int i=0;i<5;i++) writeSample(fs::path(argv[2])/("demo"+std::to_string(i)+".jsonl"),example(i));
    } else {
        checkReplayStorage();
        checkWiki();
        checkWeightRatios(temp);
        checkPropulsion(temp);
        checkPowerAndWep(temp);
        checkJetTimers(temp);
        checkIndexedFuel(temp);
        checkFuel();
        checkJournal(temp);
        checkCooling(temp);
        for(RECT screen:{RECT{0,0,1920,1080},RECT{-2560,-360,0,1080},RECT{100,120,1380,840}}) {
            const int w=screen.right-screen.left,h=screen.bottom-screen.top;
            for(int size:{12,18,32}) for(bool horizontal:{true,false}) {
                Layout l=all(); l.font=size; l.horizontal=horizontal;
                auto r=measureHud(l,screen,Count,4).rect;
                TEST(r.left>=screen.left && r.right<=screen.left+.40*w);
                TEST(r.top>=screen.top+.30*h-1 && r.bottom<=screen.top+.68*h+1);
                l.x=l.y=1;
                r=measureHud(l,screen,Count,4).rect;
                TEST(r.left>=screen.left && r.top>=screen.top && r.right==screen.right && r.bottom==screen.bottom);
            }
        }
        auto feed=[](const S& body,DWORD error=0) {return responseEvent(0,0,200,error,body);};
        for(const char* body:{"null","{}","{","{\"valid\":1}","[]",""})
            TEST(feed(body).health==Health::malformed);
        TEST(feed("{\"valid\":false}").health==Health::inactive);
        TEST(responseEvent(0,0,503,0,"{}").health==Health::unavailable);
        TEST(responseEvent(1,0,200,0,R"({"valid":true,"type":"yak-3"})").model=="yak-3");
        TEST(responseEvent(2,0,200,0,R"({"valid":false})").mapInfo);
        for(int i=0;i<10;i++) {
            TEST(feed("",ERROR_TIMEOUT).health==Health::unavailable);
            TEST(feed(R"({"valid":true,"IAS, km/h":250})").values[IAS]==250);
        }
        Flight f;
        auto a=decode(100,false,{{"valid",true},{"Vy, m/s",0},{"RPM 2",2400},{"throttle 2, %",88},{"oil temp 2, C",70}});
        f.push(a);
        TEST(f.value(Climb,false)==L"0" && f.value(Fuel,false)==L"—" && f.engines.size()==1);
        TEST(f.engines.at(2)[Throttle]==88 && !f.engines.at(2)[Water]);
        f.push(decode(600,true,{{"valid",false}})); TEST(f.state==Status::Flying);
        a.t=900; f.push(a); TEST(!f.timeout(1899,false)); f.push(f.timeout(1900,false).value());
        TEST(!f.v[Climb] && f.state==Status::Lost);
        for(int i=0;i<=200;i++) {
            a.t=2000+i*100; a.values[Alt]=1000.+.5*i; a.values[TAS]=360.; a.values[Fuel]=120.-.05*i;
            f.push(a);
            if(!i) TEST(std::abs(f.v[Energy].value()-1510)<1);
        }
        TEST(std::abs(f.v[Rate].value()-5)<.001 && std::abs(f.v[Range].value()-220)<.001);
        a.t+=100; a.values[Fuel]=130; f.push(a); TEST(!f.v[Range]);
        Flight soak;
        Event testSample=decode(0,false,{{"valid",true},{"H, m",1000},{"TAS, km/h",360},{"Mfuel, kg",300}});
        int gaps=0,restored=0;
        for(int step=0;step<72000;step++) {
            Ms now=step*100LL;
            if(step%7200>=300 && step%7200<315) {
                if(auto timeout=soak.timeout(now,false)) { soak.push(*timeout); ++gaps; }
            } else {
                auto before=soak.state;
                testSample.t=now;soak.push(testSample);
                if(before==Status::Lost && soak.state==Status::Flying) ++restored;
            }
        }
        TEST(gaps==10 && restored==10);
        TEST(soak.history.drops.empty() && soak.history.e.size()==21 && !soak.v[Range]);
        Profiles profiles,back;
        profiles.white["p-51h-5_na"]={112,93};
        profiles.models["sample-01"]=all(); profiles.common.x=.4; profiles.common.y=.7;
        profiles.common.order={Rate,Fuel,EngineRpm,Wep}; profiles.common.alpha=0;
        auto file=temp/"profiles.json";
        profiles.save(file); back.load(file);
        TEST(contents(file).find("rules")==S::npos && contents(file).find("muted")==S::npos &&
             contents(file).find("sound")==S::npos);
        TEST(back.white==profiles.white);
        TEST(back.common.order==profiles.common.order && back.common.x==.4 && back.common.y==.7 && back.common.alpha==0);
        TEST(back.get("sample-01").engines && !back.get("unknown").engines);
        auto legacy=Json::parse(contents(file));
        legacy["version"]=4;
        legacy["common"]["fields"]={8,7,9,10,11,13,14,15,16};
        std::ofstream(file)<<legacy; back.load(file);
        TEST(back.common.order==std::vector<int>({8,7,9,10,11,Boost,13,14,15,16}));
        legacy["common"]["fields"]=profiles.common.order;
        legacy["version"]=3;
        legacy["muted"]=true; legacy["common"]["sound"]=true;
        legacy["common"]["rules"]={{{"enabled",true},{"limit",100}}};
        std::ofstream(file)<<legacy; back.load(file);
        TEST(back.common.order==std::vector<int>({Rate,Fuel,EngineRpm,Wep,Boost}) && back.white==profiles.white && back.common.alpha==0);
        back.save(file);
        TEST(contents(file).find("rules")==S::npos && !Json::parse(contents(file)).contains("muted"));
        legacy["version"]=1;
        legacy.erase("white_limits_c");
        legacy["common"]["fields"]={9,7,3,4,6,8,10,11,12};
        std::ofstream(file)<<legacy; back.load(file);
        TEST(back.common.order==std::vector<int>({9,7,3,4,6,8,10,11,Boost,12,13,14,15,16}) && back.common.alpha==0);
        back.common.order.resize(10); back.save(file); back.load(file);
        TEST(back.common.order.back()==EngineRpm && !back.common.has(EnginePower));
        legacy["version"]=2;
        legacy["common"]["fields"]={3,4,6,7,8,9,10,11,13};
        std::ofstream(file)<<legacy; back.load(file);
        TEST(back.common.order==std::vector<int>({3,4,6,7,8,9,10,11,Boost,13,14,15,16}) && back.common.alpha==0);
        back.common.order.resize(10); back.save(file); back.load(file);
        TEST(!back.common.has(Cooling) && !back.common.has(EngineRpm) && back.common.has(EnginePower));
        std::ofstream(file)<<"broken"; bool caught=false;
        try { back.load(file); } catch(...) { caught=true; }
        TEST(caught && !fs::exists(file) && back.common.order==Layout{}.order);
        saveLayout(file,profiles.common); TEST(loadLayout(file).order==profiles.common.order);
        TEST(loadLayout(file).alpha==0);
        Layout old; old.order={IAS,Alt,Climb,Load,Fuel,TAS,Mach,AoA,Energy,Rate,Range};
        old.engines=true; old.horizontal=true; old.x=.51; old.y=.03; old.color=3; old.alpha=20;
        profiles.common=old;
        profiles.models["p-51h-5_na"].order={IAS,Rate,Alt,Fuel,TAS};
        profiles.save(file); back.load(file);
        TEST(back.common.order==all().order && back.common.horizontal && back.common.engines);
        TEST(back.common.color==3 && back.common.alpha==20 && back.common.x==.51 && back.common.y==.03);
        TEST(back.get("p-51h-5_na").order==std::vector<int>({Rate,Fuel}));
        for(auto order:{std::vector<int>{IAS,Alt,Climb,TAS},std::vector<int>{IAS,Alt,Climb,Load,Fuel}}) {
            old.order=order; saveLayout(file,old); TEST(loadLayout(file).order==Layout{}.order);
        }
        for(int bad:{-1,101}) {
            old.alpha=bad; saveLayout(file,old);
            bool rejected=false;
            try { loadLayout(file); } catch(...) { rejected=true; }
            TEST(rejected);
        }
        for(int field:{IAS,Alt,Climb,TAS}) TEST(!all().has(field) && !Layout{}.has(field));
        TEST(W(spec[Energy].code)==L"机械能高度" && W(spec[Rate].code)==L"SEP");
        TEST(W(spec[Range].code)==L"剩余续航" && W(spec[Wep].code)==L"剩余加力");
        TEST(W(spec[EngineRpm].code)==L"转速" && unit(EngineRpm,true)==L"rpm");
        TEST(W(spec[EnginePower].code)==L"功率" && unit(EnginePower,false)==L"hp");
        TEST(W(spec[PropEfficiency].code)==L"桨效" && W(spec[Cooling].label)==L"推荐散热" && W(spec[Flaps].code)==L"襟翼");
        TEST(unit(Range,false).empty() && unit(Wep,true).empty());
        for(int i=0;i<5;i++) {
            auto fileName=(argc>1?fs::path(argv[1]):temp)/("demo"+std::to_string(i)+".jsonl");
            if(argc==1) writeSample(fileName,example(i));
            Timeline tape; tape.read(fileName);
            Flight linear,random; size_t forward=0,jump=0;
            for(Ms t:{0LL,15000LL,20000LL,20987LL,30000LL,45620LL,59999LL,60000LL}) {
                tape.advance(linear,forward,t); tape.seek(random,jump,t);
                TEST(linear.v==random.v && linear.state==random.state && linear.model==random.model
                    && linear.engines==random.engines);
            }
            size_t cursor=0; tape.seek(f,cursor,8000); auto v=f.v;
            tape.seek(f,cursor,44000); tape.seek(f,cursor,8000); TEST(f.v==v);
            if(i==0) {
                TEST(f.value(Wep,false)==L"08:30" && f.value(EngineRpm,false)==L"3000");
                TEST(f.value(EnginePower,false)==L"2186.4");
                TEST(f.v[Cooling] && f.v[Flaps]==0 && f.engines.at(1)[Efficiency]);
                tape.seek(f,cursor,25000);
                TEST(f.value(Wep,false)==L"08:18" && f.value(EngineRpm,false)==L"2550");
                TEST(f.value(EnginePower,false)==L"1325.5");
                tape.seek(f,cursor,60000);
                TEST(f.value(Wep,false)==L"07:58");
            }
            if(i==1) TEST(f.state==Status::Waiting && !f.v[IAS]);
            if(i==2) TEST(!f.v[Climb] && !f.v[Fuel]);
            if(i==3) { TEST(f.state==Status::Lost); tape.advance(f,cursor,10000); TEST(f.state==Status::Flying); }
            if(i==4) {
                TEST(f.engines.size()==1); tape.advance(f,cursor,16000); TEST(f.engines.size()==2);
                tape.advance(f,cursor,31000); TEST(f.model.empty() && f.engines.size()==1);
                tape.advance(f,cursor,46000); TEST(f.model=="sample-01");
            }
        }
        auto mixed=temp/"mixed.jsonl";
        std::ofstream(mixed)<<R"({"type":"snapshot","endpoint":"/state","elapsed_ms":10,"data":{"valid":true,"Ny":1}}
{"type":"batch","endpoint":"/gamechat","elapsed_ms":1,"data":["private"]}
{"type":"snapshot","endpoint":"/state","elapsed_ms":0,"data":{"valid":true,"Ny":0}}
{"type":"snapshot","endpoint":"/state","elapsed_ms":10,"data":{"valid":true,"Ny":2}}
{"type":"unavailable","endpoint":"/state","elapsed_ms":4000}
{"type":"snapshot","endpoint":"/state","elapsed_ms":5000,"data":{"valid":true,"Ny":4}}
{"type":)";
        Timeline tape; tape.read(mixed);
        TEST(tape.truncated && tape.events.size()==5 && !tape.points[3].valid && tape.points[4].cut);
        size_t k; tape.seek(f,k,3500); TEST(f.v[Load]==2);
        tape.csv(temp/"test.csv",10,4000,Layout{});
        auto text=contents(temp/"test.csv");
        TEST(text.find("private")==S::npos && text.find("4000,0,,,,,")!=S::npos);
    }
    fs::remove_all(temp);
    std::cout<<tests<<" checks passed\n";
    return 0;
} catch(std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
