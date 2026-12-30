#include "recording.hpp"
#include "codec.hpp"
#include "validation.hpp"

namespace wt {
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
}
