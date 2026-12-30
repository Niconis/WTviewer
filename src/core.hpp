#pragma once
#include <windows.h>
#include <array>
#include <atomic>
#include <limits>
#include <chrono>
#include <nlohmann/json.hpp>
#include <optional>
#include <map>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <vector>
#include <cmath>
#include <algorithm>
#include <cwchar>
#include <utility>

namespace wt {
using Json=nlohmann::json;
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
inline Num enginePower(const MotorData& m,Num tas) {
    if(!needsPropulsivePower(m)) return m[Hp];
    if(!tas || *tas<0) return {};
    // kgf × m/s -> watts -> mechanical horsepower. Keep raw hp for WEP detection.
    return *m[Thrust]*9.80665*(*tas/3.6)/745.6998715822702;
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
Event decode(Ms t, bool indicators, const Json& data);
struct Layout {
    std::vector<int> order{Load,Fuel,Energy,Rate,Range,Wep,Boost,EngineRpm,EnginePower,PropEfficiency,Cooling,Flaps,ThrustWeight};
    bool horizontal=false, imperial=false, engines=false;
    int font=18, alpha=78, color=0;
    double x=-1, y=-1;
    bool has(int i) const { return std::find(order.begin(),order.end(),i)!=order.end(); }
    void full() { order.assign(std::begin(displayFields),std::end(displayFields)); engines=true; }
};
struct Profiles {
    bool visible=true;
    Layout common;
    std::map<S,Layout> models;
    std::map<S,WhiteLimits> white;
    bool bound(const S& id) const { return !id.empty() && models.count(id); }
    Layout& get(const S& id) { return bound(id) ? models.at(id) : common; }
    void load(const fs::path& path);
    void save(const fs::path& path) const;
};
struct HudSize {
    int cols=1, width=0, height=0;
    int caption=0, colWidth=0, labelWidth=0, unitWidth=0;
    float scale=1;
    RECT rect{};
};
HudSize measureHud(const Layout& l,RECT anchor,int fields,int engines);
void saveLayout(const fs::path& path, const Layout& l);
Layout loadLayout(const fs::path& path);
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
    std::map<std::pair<int,int>,std::deque<Sample>> trends;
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
    W value(int i, bool imperial,int engine=0) const;
};
inline W unit(int i,bool imperial) { return imperial ? spec[i].us : spec[i].unit; }
// All incoming numbers are finite. A NaN in packed storage denotes a
// missing channel, so zeros and full double precision survive a seek.
inline double packed(Num n) {return n.value_or(std::numeric_limits<double>::quiet_NaN());}
inline Num unpacked(double n) {return std::isfinite(n)?Num{n}:Num{};}
struct PlotReadings {
    double data[Fuel+2];
    PlotReadings(const Values& v) {
        for(int i=0;i<=Fuel;i++) data[i]=packed(v[i]);
        data[Fuel+1]=packed(v[Range]);
    }
    Num operator[](int i) const {
        if(i==Range) return unpacked(data[Fuel+1]);
        return i>=0 && i<=Fuel?unpacked(data[i]):Num{};
    }
};
struct Point {
    Ms t{};
    PlotReadings v;
    bool valid=false;
    bool cut=false;
};
struct Timeline {
    // Store the timestamp index separately. Indicators only need a reference
    // to the aircraft, not a blank array of readings and an empty engine map.
    struct Index { Ms t; unsigned payload; Health health; bool indicators; };
    struct Identity { S model; WhiteLimits calibrated; std::optional<WepSeed> seed; };
    struct State { Tanks tanks; double raw[Energy],wep,flaps; unsigned begin,end; };
    struct Engine {double readings[MotorCount]; int id;};
    std::vector<Index> events;
    std::vector<Identity> types;
    std::vector<State> states;
    std::vector<Engine> motors;
    void add(const Event& e);
    Event event(size_t i) const;
    std::vector<Point> points;
    // A cumulative timer can depend on the entire flight before a seek.
    static constexpr size_t checkpointStep=1024;
    std::vector<Flight> checkpoints;
    Ms end=0;
    int bad=0;
    bool truncated=false;
    void prepare(const std::atomic_bool* cancel=nullptr);
    void read(const fs::path& file,const std::atomic_bool* cancel=nullptr);
    void seek(Flight& f,size_t& cursor,Ms time) const;
    void advance(Flight& f,size_t& cursor,Ms time,const std::function<void(const Event&)>& step={}) const;
    void csv(const fs::path& file,Ms start,Ms stop,const Layout& layout) const;
};
Timeline example(int id);
Json row(const Event& e,const Layout& l,Ms base);
class Recorder {
    std::ofstream out;
    Ms base{};
    Layout selection;
public:
    bool on() const { return out.is_open(); }
    void start(const fs::path& path,Ms now,const Layout& l);
    void add(const Event& e);
    void stop(Ms now);
};
}
