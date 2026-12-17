#include "core.hpp"
#include <string_view>

namespace wt {
namespace {
// War-Thunder-Datamine, gamedata/flightmodels/fm/*.blkx, 2026-12-16.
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
}
void WepTimer::configure(const S& model) {
    *this={};
    S id=model;
    for(auto& c:id) if(c>='A' && c<='Z') c=char(c-'A'+'a');
    for(const auto& limit:limits) {
        auto names=limit.ids;
        while(!names.empty()) {
            auto end=names.find(' ');
            if(names.substr(0,end)==id) {
                left=full=limit.seconds;
                engineCount=limit.engines;
                return;
            }
            if(end==names.npos) break;
            names.remove_prefix(end+1);
        }
    }
}
Num WepTimer::remaining(Ms t) const {
    if(last<0) return {};
    return std::max(0.,left-burn*double(std::max(0LL,t-last))/1000.);
}
void WepTimer::update(Ms t,const Engines& engines,Num recorded,bool refilled) {
    if(!full) return;
    // The last observed throttle applies until this sample, including the
    // interval ending at a throttle reduction. Never charge an unknown gap.
    left=refilled?full:remaining(t).value_or(left);
    if(recorded && *recorded>=0 && *recorded<=full) left=*recorded;
    int running=0,observed=0;
    for(const auto& [id,m]:engines) {
        if(!m[Throttle]) continue;
        ++observed;
        if(*m[Throttle]>100 && (!m[Rpm] || *m[Rpm]>0)) ++running;
    }
    burn=double(std::min(running,engineCount))/engineCount;
    last=observed?t:-1;
}
}
