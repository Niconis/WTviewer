#pragma once
#include "layout.hpp"
#include <functional>

namespace wt {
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
    std::vector<Index> events;
    std::vector<Identity> types;
private:
    struct Position { unsigned block,offset; };
    std::vector<Position> states;
    std::vector<std::vector<unsigned char>> blocks;
    unsigned store(const Event& e);
    void restore(unsigned payload,Event& e) const;
public:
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
}
