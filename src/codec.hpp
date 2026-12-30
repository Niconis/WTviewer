#pragma once
#include "layout.hpp"
#include <nlohmann/json.hpp>

namespace wt {
using Json=nlohmann::json;
Event decode(Ms t,bool indicators,const Json& data);
Event mapStatus(Ms t,const Json& data);
Json row(const Event& e,const Layout& l,Ms base);
}
