#pragma once
#include <stdexcept>

namespace wt {
inline void require(bool ok) { if(!ok) throw std::runtime_error("invalid data"); }
}
