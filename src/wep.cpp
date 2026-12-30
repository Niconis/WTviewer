#include "core.hpp"
#include <string_view>

namespace wt {
namespace {
// War-Thunder-Datamine, gamedata/flightmodels/fm/*.blkx, 2.63.0.26.
// Mass.MaxNitro / (Afterburner.NitroConsumption * engine count) gives
// seconds with all engines on WEP. Match whole IDs only, including variants.
struct Limit {
    double seconds;
    int engines;
    std::string_view ids;
};
constexpr Limit limits[]={
    {39/.076,1,"p-51h-5_na p-51h-5-na p-51h p51h p51h-5-na f4u-1a f4u-1a_usmc f4u-1a_japan f4u-1c f4u-1d"},
    {45/.0625,1,"f4u-4 f4u-4b f4u-4b_vmf_214 f4u-6_au-1 f4u-7"},
    {54/.074,1,"f6f-3 f6f-5 f6f-5_france f6f-5n f6f-5n_france"},
    {54.5/.05,1,"f8f1 f8f1b f8f1b_france"},
    {92/.0625,1,"am-1_mauler"},
    {113/.1569,1,"p-47d-28 p-47d-30 p-47d_30_china p-47d_30_italy"},
    {113/.1255,1,"p-47d p-47d_ussr p-47d_luftwaffe"},
    {57/.1255,1,"p-47d_16_re p-47d_16_re_germany p-47d_22_re p-47d_22_re_france p-47d_23_re p-47d_23_ra_china_rocaf"},
    {113.56/.1577,1,"p-47m-1-re p-47m-1-re_boxted p-47n-15 f_47n_25_re_china"},
    {84.7/.094,1,"p-63a-10 p-63a-10_ussr p-63c-5 p-63c-5_france p-63c-5_ussr p-63c-5_kingcobra_animal_version"},
    {223/2.4,1,"av_8a av_8c av_8s_thailand av_8s_late_thailand harrier_frs1 harrier_frs1_early "
                "harrier_gr1 harrier_gr3 sea_harrier_fa2"},
    {227/2.4,1,"av_8b_na av_8b_plus av_8b_plus_italy harrier_gr7 harrier_t10"},
    {16/.05/2,2,"ia_58a_pucara"},
    {2500/.7/4,4,"me_264"},
    {33/.05,1,"fr_1_fireball"},
    {227/2.27,1,"f-80"},
    {85/2.,1,"f9f-2"},
    {85/1.54,1,"f9f-5"},
    {63/.05,1,"bf-109g-6 bf-109g-6_erla_finland bf-109g-6_finland bf-109g-10 bf-109g-14 bf-109g-14as bf-109k-4"},
    {85/.048,1,"fw-190d-9 fw-190d-9_ussr fw-190d-12 fw-190d-13"},
    {127/.048,1,"ta-152c"},
    {168/.048,1,"ta-152h-1"},
    {70/.1577,1,"a6m6c"},
    {116/.0942,1,"a7m1 a7m2"},
    {85/.1255,1,"b6n1 b6n2 b6n2a"},
    {126/.06,1,"b7a2_homare_23 j2m2 j2m3 j2m4 j2m4_kai j2m5 j2m5_30mm n1k1_ja n1k2_j n1k2_jko"},
    {290/.085,1,"j6k1"},
    {150/.075,1,"j7w1"},
    {132/.094,1,"ki_100_2 ki_100_early"},
    {110/.46,1,"ki_43_3_ko"},
    {126/.46,1,"ki_43_3_otsu"},
    {110/.061,1,"ki_44_2_hei ki_44_2_hei_china ki_44_2_otsu"},
    {132/.06,1,"ki_84_hei ki_84_ko ki_84_ko_china ki_84_otsu"},
    {200/.2,1,"ki_87"},
    {260/.2,1,"ki_94_2"},
    {162.8/.09/2,2,"a-26b a-26c a-26c-45-dt"},
    {90/.0625/2,2,"f-82e"},
    {121/.087/2,2,"f7f1 f7f3"},
    {242/.1577/2,2,"p-61c_1"},
    {98.4/.1577/2,2,"p-61a_1"},
    {150/.048/2,2,"do_335b_2"},
    {70/.0195/2,2,"me-410a-1 me-410a-1_u2 me-410a-1_u4 me-410b-1 me-410b-1_u2 me-410b-2_u4 me-410b-6_r3"},
    {250/.1577/2,2,"j5n1"},
    {170/.0942/2,2,"ki-83"},
    {200/.0942/2,2,"ki_102_otsu ki_108 ki_93_1_ko"}
};
// First is the one-based 8111 engine index. Divide shared fuel by total
// flow. Paired independent JATO bottles burn concurrently, not in series.
struct Booster {
    double seconds;
    int first,count;
    bool oneShot;
    std::string_view ids;
};
// /state on the C-2b lost 10.38 kg/s at both 100% and 110% main throttle.
constexpr double c2bFlow=4.72*2*1.1;
constexpr Booster boosters[]={
    {1700/9.,3,1,false,"me-262c-1a"},
    {1700/c2bFlow,3,2,false,"me-262c-2b"},
    {1080/9.,2,1,false,"mirage_3c mirage_3e mirage_3s_c70_switzerland"},
    {40.5/8,2,2,true,"a_4b a_4e_early a_4e_early_iaf a_4e_late_iaf a_4h a_4n a_4ptm_malaysia"},
    {125/4.,3,2,true,"arado-234 arado_234b_2_mt"},
    {380/14.6/2,3,2,true,"il_28 il_28sh il_28_china il_28_german il_28_hungary il_28_killstreak il_28_china_killstreak"},
    {760/14.6/4,3,4,true,"tu_14t"},
    {700/59./2,3,2,true,"kitsuka"},
    {120/2./3,3,3,true,"ia_58a_pucara"},
    {450/2./12,3,12,true,"b_66b"},
    {900/4./6,5,6,true,"me_264"}
};
bool matches(std::string_view ids,std::string_view model) {
    while(!ids.empty()) {
        auto end=ids.find(' ');
        if(ids.substr(0,end)==model) return true;
        if(end==ids.npos) break;
        ids.remove_prefix(end+1);
    }
    return false;
}
}
std::vector<S> powerModels() {
    std::vector<S> ids;
    auto add=[&](std::string_view names) {
        while(!names.empty()) {
            auto end=names.find(' ');
            ids.emplace_back(names.substr(0,end));
            if(end==names.npos) break;
            names.remove_prefix(end+1);
        }
    };
    for(const auto& limit:limits) add(limit.ids);
    for(const auto& booster:boosters) add(booster.ids);
    return ids;
}
void WepTimer::configure(const S& model) {
    *this={};
    S id=model;
    for(auto& c:id) if(c>='A' && c<='Z') c=char(c-'A'+'a');
    for(const auto& limit:limits) if(matches(limit.ids,id)) {
        injection={limit.seconds,limit.seconds,0,1,limit.engines};
        break;
    }
    for(const auto& b:boosters) if(matches(b.ids,id)) {
        rocket={b.seconds,b.seconds,0,b.first,b.count,b.oneShot};
        break;
    }
    // Indexed fuel already accounts for prior use, pauses and restarts.
    if(id=="me-262c-2b") boosterFlow=c2bFlow;
    if(id=="me-262c-1a") boosterFlow=9.;
    if(id=="mirage_3s_c70_switzerland") jato={120/8.,120/8.,0,3,2,true};
    if(id=="bi") rocketFlow=6.;
    if(id=="j8m1") rocketFlow=4.3;
    if(id=="me-163b" || id=="me-163b-0") rocketFlow=4.5;
    const bool optionalSEPR=rocket.first==2 && !rocket.oneShot;
    fuelJet=!id.empty() && !injection.full && !rocketFlow && (!rocket.full || optionalSEPR || id=="me-262c-2b");
}
Num WepTimer::Reserve::remaining(Ms t) const {
    if(last<0) return {};
    return std::max(0.,left-burn*double(std::max(0LL,t-last))/1000.);
}
void WepTimer::Reserve::update(Ms t,const Engines& engines) {
    if(!full) return;
    left=remaining(t).value_or(left);
    // A solid booster keeps firing even if its telemetry disappears at jettison.
    if(oneShot && burn>0) { last=t; return; }
    int running=0, observed=0;
    for(int id=first;id<first+count;++id) {
        auto it=engines.find(id);
        if(it==engines.end()) continue;
        const auto& m=it->second;
        if(first==1) {
            if(!m[Throttle]) continue;
            if(*m[Throttle]>100 && m[Rpm].value_or(1)>0) ++running;
        } else {
            // Rocket RPM can be zero while producing thrust. Never infer
            // ignition from the turbojet throttle or a missing channel.
            if(!m[Thrust] && !m[Throttle]) continue;
            if(m[Thrust].value_or(m[Throttle].value_or(0))>0) ++running;
        }
        ++observed;
    }
    burn=oneShot?double(running>0):double(running)/count;
    last=observed?t:-1;
}

// Ordinary afterburners consume the main tank. Learn mass flow only during
// contiguous afterburner use, keeping the last measured rate at dry power.
void WepTimer::FuelRate::update(Ms t,Num fuel,const Engines& engines,Num recorded) {
    seconds.reset();
    auto it=engines.find(1);
    if(!fuel || *fuel<0 || it==engines.end()) { start=last=-1; return; }
    const auto& m=it->second;
    if(!m[Thrust] || !m[Throttle] || !jetMotor(m)) {
        start=last=-1;
        return;
    }
    if(recorded && *recorded>0 && *fuel>0) rate=*fuel / *recorded;
    if(*fuel==0) {
        if(rate>0 || *m[Throttle]>100) seconds=0.;
        start=last=-1;
        return;
    }
    if(*m[Throttle]<=100 || m[Rpm].value_or(1)<=0 || *m[Thrust]<=0) start=last=-1;
    else {
        // Ignore tank drops and restart sampling after changes in reheat.
        if(last<0 || t<last || *m[Throttle]!=throttle || *fuel>previous ||
           previous-*fuel>2.+.035*(t-last)) {
            start=t; initial=*fuel; drops=0;
        } else if(*fuel<previous) {
            ++drops;
            const double dt=(t-start)*.001;
            if(dt>=4 && drops>=3 && initial-*fuel>=2) {
                rate=(initial-*fuel)/dt;
                if(dt>=12) { start=t; initial=*fuel; drops=0; }
            }
        }
        throttle=*m[Throttle]; previous=*fuel; last=t;
    }
    if(rate>0 && *fuel/rate<1.e7) seconds=*fuel/rate;
}
std::optional<WepSeed> WepTimer::snapshot(Ms t) const {
    // A one-shot motor may already have disappeared from /state.
    if(!rocket.full) return {};
    auto left=[t](const Reserve& r){return r.remaining(t).value_or(r.left);};
    return WepSeed{left(injection),left(rocket),left(jato),jet.rate};
}
void WepTimer::restore(const WepSeed& seed) {
    auto apply=[](Reserve& r,double seconds) {
        if(seconds>=0 && seconds<=r.full) {
            r.left=seconds;
            if(r.oneShot && seconds<r.full) r.burn=1;
        }
    };
    apply(injection,seed[0]); apply(rocket,seed[1]); apply(jato,seed[2]);
    if(fuelJet && seed[3]>0 && seed[3]<100) jet.rate=seed[3];
}
void WepTimer::interrupt() {
    injection.last=rocket.last=jato.last=-1;
    jet={};
}
void WepTimer::update(Ms t,const Engines& engines,Num fuel,Num recorded,bool refilled,const Tanks& tanks) {
    if(refilled) {
        interrupt();
        for(auto* r:{&injection,&rocket,&jato}) { r->left=r->full; r->burn=0; }
    }
    injection.update(t,engines);
    rocket.update(t,engines);
    jato.update(t,engines);
    if(injection.full && recorded && *recorded>=0 && *recorded<=injection.full) injection.left=*recorded;
    if(fuelJet) jet.update(t,fuel,engines,recorded);
    // When tank telemetry exists, use the actual mass rather than integrating
    // over a main throttle or a nonexistent third engine.
    if(rocket.full && tanks.mass>=0 && (tanks.capacity<0 || tanks.mass<=tanks.capacity)) {
        const double flow=boosterFlow>0?boosterFlow:tanks.capacity/rocket.full;
        if(flow>0) {
            rocket.left=std::min(rocket.full,tanks.mass/flow);
            rocket.last=t; rocket.burn=0;
        }
    }
    if(jato.full && tanks.second>=0) {
        jato.left=std::min(jato.full,std::max(tanks.second,tanks.third)/8.);
        jato.last=t; jato.burn=0;
    }
    if(rocketFlow) jet.seconds=fuel && *fuel>=0?Num{*fuel/rocketFlow}:Num{};
}
Num WepTimer::remaining(Ms t) const {
    return injection.full?injection.remaining(t):jet.seconds;
}
Num WepTimer::boostRemaining(Ms t) const {
    const auto takeoff=jato.remaining(t);
    if(takeoff && *takeoff>0 && (jato.burn || *takeoff<jato.full)) return takeoff;
    if(auto main=rocket.remaining(t)) return main;
    return takeoff;
}
}
