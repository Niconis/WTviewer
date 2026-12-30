#pragma once
#include <windows.h>
#include <array>
#include <string>
#include <stdexcept>
#include <atomic>
#include <limits>
#include <chrono>
#include <optional>
#include <map>
#include <deque>
#include <filesystem>
#include <vector>
#include <cmath>
#include <algorithm>
#include <cwchar>
#include <utility>

namespace wt {
enum class Health { waiting, online, inactive, unavailable, malformed };
inline bool receivedData(Health health) { return health==Health::online || health==Health::inactive; }
namespace fs = std::filesystem;
using Ms = long long;
using Num = std::optional<double>;
using W = std::wstring;
using S = std::string;
using Clock = std::chrono::steady_clock;
inline Ms ticks(Clock::time_point p = Clock::now()) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(p.time_since_epoch()).count();
}
std::vector<S> thermalModels();
std::vector<S> powerModels();
W wide(const S& s);
W fixed(double n, int prec = 0);
W duration(Ms t);
S stamp();
// Field numbers are persisted in v1 profiles. Raw telemetry stays available to
// the overview, charts and estimators even when it isn't a selectable HUD item.
enum Field { IAS, Alt, Climb, Load, Fuel, TAS, Mach, AoA, Energy, Rate, Range, Wep, EngineRpm, EnginePower,
             PropEfficiency, Cooling, Flaps, OilCooling, Boost, ThrustWeight, Count };
inline constexpr int displayFields[]={Load,Fuel,Mach,AoA,Energy,Rate,Range,Wep,Boost,EngineRpm,EnginePower,PropEfficiency,Cooling,Flaps,ThrustWeight};
enum Motor { Throttle, Rpm, Oil, Water, Hp, Efficiency, Radiator, OilRadiator, Manifold, Magneto, Thrust, MotorCount };
S engineKey(int id,int motor);
inline constexpr Motor motorFor(int field) {
    return field==EngineRpm?Rpm:field==EnginePower?Hp:field==PropEfficiency?Efficiency:MotorCount;
}
struct Spec {
    const char* key;
    const wchar_t *label, *code, *unit, *us;
    double factor;
    int decimals;
};
inline constexpr Spec spec[] = {
    {"IAS, km/h", L"表速", L"IAS", L"km/h", L"kt", 1/1.852, 0},
    {"H, m", L"高度", L"ALT", L"m", L"ft", 1/0.3048, 0},
    {"Vy, m/s", L"垂直速度", L"V/S", L"m/s", L"ft/min", 60/0.3048, 1},
    {"Ny", L"过载", L"G", L"g", L"g", 1, 2},
    {"Mfuel, kg", L"剩余燃油", L"FUEL", L"kg", L"lb", 1/0.45359237, 1},
    {"TAS, km/h", L"真空速", L"TAS", L"km/h", L"kt", 1/1.852, 0},
    {"M", L"马赫数", L"MACH", L"", L"", 1, 2},
    {"AoA, deg", L"迎角", L"AOA", L"°", L"°", 1, 1},
    {"energy_m", L"机械能高度", L"机械能高度", L"m", L"ft", 1/0.3048, 0},
    {"rate_mps", L"SEP", L"SEP", L"m/s", L"ft/min", 60/0.3048, 1},
    {"remaining_s", L"剩余续航", L"剩余续航", L"", L"", 1, 0},
    {"wep_remaining_s", L"剩余加力", L"剩余加力", L"", L"", 1, 0},
    {"RPM", L"转速", L"转速", L"rpm", L"rpm", 1, 0},
    {"power, hp", L"功率", L"功率", L"hp", L"hp", 1, 1},
    {"efficiency, %", L"桨效", L"桨效", L"%", L"%", 1, 0},
    {"recommended_radiator_pct", L"推荐散热", L"推荐散热", L"", L"", 1, 0},
    {"flaps, %", L"襟翼", L"襟翼", L"%", L"%", 1, 0},
    {"recommended_oil_radiator_pct", L"滑油散热器", L"滑油散热器", L"%", L"%", 1, 0},
    {"boost_remaining_s", L"剩余助推", L"剩余助推", L"", L"", 1, 0},
    {"thrust_to_weight", L"推重比", L"推重比", L"", L"", 1, 3}
};
static_assert(std::size(spec) == Count);
// Keep one persisted layout slot. Power/weight is stored in hp/kg.
inline constexpr Spec powerWeightSpec={"power_to_weight_hp_per_kg", L"功重比", L"功重比", L"hp/kg", L"hp/lb", 0.45359237, 3};
bool usesPowerWeight(const S& model);
using Values = std::array<Num, Count>;
using Engines = std::map<int, std::array<Num, MotorCount>>;
using WhiteLimits=std::array<int,2>; // main, oil in Celsius. Zero pair uses the FM.
inline bool validLimits(const WhiteLimits& a) {
    return a[0]>=30 && a[0]<=450 && a[1]>=30 && a[1]<=250;
}
// Initial reserves for a manual recording with rocket boosters.
using WepSeed=std::array<double,4>; // injection, rocket, JATO (seconds), jet flow (kg/s)
// /state reports extra fuel systems separately from the main fuel mass.
// Negative values denote absent readings. Zero is an exhausted tank.
struct Tanks {
    double mainCapacity=-1, capacity=-1, mass=-1, second=-1, third=-1;
};
inline bool jetMotor(const std::array<Num,MotorCount>& m) {
    // Jets also publish placeholder hp, efficiency and manifold pressure.
    return !m[Magneto] && m[Hp].value_or(0)==0 && m[Efficiency].value_or(0)==0 &&
           m[Manifold].value_or(1)==1;
}
std::vector<S> massModels();
using MotorData=std::array<Num,MotorCount>;
inline bool needsPropulsivePower(const MotorData& m) {
    return m[Thrust] && (!m[Hp] || (*m[Hp]==0 && !m[Magneto] && *m[Thrust]>0));
}
inline double hpPerKgf(double tasKmh) {
    return 9.80665*(tasKmh/3.6)/745.6998715822702;
}
inline Num enginePower(const MotorData& m,Num tas) {
    if(!needsPropulsivePower(m)) return m[Hp];
    if(!tas || *tas<0) return {};
    // kgf × m/s -> watts -> mechanical horsepower. Keep raw hp for WEP detection.
    return *m[Thrust]*hpPerKgf(*tas);
}
struct Event {
    std::optional<WepSeed> seed;
    Ms t{};
    bool indicators{};
    Health health = Health::waiting;
    S model;
    WhiteLimits calibrated{};
    Values values{};
    Tanks tanks;
    Engines engines;
    DWORD status{}, error{};
    Ms request{};
    bool fallback=false, mapInfo=false, parkedPreview=false;
    bool ok() const { return health == Health::online; }
};
struct Estimates {
    std::deque<std::pair<Ms,double>> e,drops;
    Ms fuelStart=-1,lastFuelTime=-1;
    Num lastFuel,remaining;
    void apply(Ms t, Values& v);
    Num endurance(Ms t,Num fuel);
};
struct WepTimer {
    struct Reserve {
        double full=0, left=0, burn=0;
        int first=1, count=1;
        bool oneShot=false;
        Ms last=-1;
        Num remaining(Ms t) const;
        void update(Ms t,const Engines& engines);
    };
    Reserve injection,rocket,jato;
    struct FuelRate {
        Ms start=-1, last=-1;
        double initial=0, previous=0, rate=0, throttle=0;
        int drops=0;
        Num seconds;
        void update(Ms t,Num fuel,const Engines& engines,Num recorded);
    } jet;
    double rocketFlow=0;
    bool fuelJet=false;
    double boosterFlow=0;
    void configure(const S& model);
    void interrupt();
    std::optional<WepSeed> snapshot(Ms t) const;
    void restore(const WepSeed& seed);
    void update(Ms t,const Engines& engines,Num fuel,Num recorded,bool refilled,const Tanks& tanks);
    Num remaining(Ms t) const;
    Num boostRemaining(Ms t) const;
};
struct ThermalModel;
struct CoolingGuide {
    struct Sample {
        Ms t;
        double temperature;
        Num opening;
        double heat,conductance;
    };
    const ThermalModel* profile=nullptr;
    WhiteLimits calibrated{};
    using Trend=std::vector<Sample>;
    std::map<std::pair<int,int>,Trend> trends;
    bool insufficient=false;
    void configure(const S& model);
    void update(Ms t,Values& v,const Engines& engines);
    bool linked() const;
    WhiteLimits limits() const;
    W target(bool imperial) const;
};
struct WikiPerformance {
    const char* id;
    double speedKmh, speedAltitudeM, ceilingM, turnSeconds, negativeG, positiveG;
    std::array<W,5> readings(bool imperial) const;
};
const WikiPerformance* wikiPerformance(const S& model);
enum class Status { Offline, Waiting, Flying, Lost, Hangar };
inline constexpr Ms staleMs=1000;
struct Flight {
    S model, previousModel;
    bool inferred=false;
    Values v{};
    Tanks tanks;
    Engines engines;
    Status state=Status::Offline;
    Ms lastState=-1, lastType=-1;
    Estimates history;
    WepTimer wep;
    CoolingGuide cooling;
    void clear(Status s);
    void push(const Event& e);
    void refreshWep(Ms now);
    std::optional<Event> timeout(Ms now,bool indicators) const;
    Num propulsionRatio() const;
    const Spec& field(int i) const;
    W fieldUnit(int i,bool imperial) const {
        const auto& item=field(i);
        return imperial?item.us:item.unit;
    }
    W value(int i, bool imperial,int engine=0) const;
};
inline W unit(int i,bool imperial) { return imperial ? spec[i].us : spec[i].unit; }
}
