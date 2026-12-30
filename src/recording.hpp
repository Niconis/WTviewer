#pragma once
#include "layout.hpp"
#include <fstream>

namespace wt {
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
