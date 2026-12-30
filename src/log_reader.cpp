#include "timeline.hpp"
#include "codec.hpp"
#include "validation.hpp"
#include <fstream>

namespace wt {
void Timeline::read(const fs::path& file,const std::atomic_bool* cancel) {
    *this={};
    std::ifstream in(file,std::ios::binary);
    require(in.good());
    S line;
    while(std::getline(in,line)) {
        if(cancel && cancel->load()) return;
        if(line.empty() || line=="\r") continue;
        auto j=Json::parse(line,nullptr,false);
        if(j.is_discarded() || !j.is_object()) {
            ++bad;
            if(in.peek()==EOF) truncated=true;
            continue;
        }
        try {
            const S& kind=j.at("type").get_ref<const S&>();
            if(kind!="snapshot" && kind!="invalid_response" && kind!="unavailable" && kind!="end") continue;
            const Ms t=j.at("elapsed_ms").get<Ms>(); require(t>=0 && t<=31536000000LL);
            if(kind=="end") { end=std::max(end,t); continue; }
            const S& path=j.at("endpoint").get_ref<const S&>();
            if(path!="/state" && path!="/indicators") continue;
            Event a;
            if(kind=="snapshot" && j.contains("data")) a=decode(t,path=="/indicators",j.at("data"));
            else {
                a.indicators=path=="/indicators"; a.t=t;
                a.health=kind=="unavailable"?Health::unavailable:Health::malformed;
            }
            add(a);
        } catch(const std::bad_alloc&) {throw;}
          catch(const std::exception&) { ++bad; }
        require(events.size()<=1500000);
    }
    require(!events.empty() && !in.bad());
    prepare(cancel);
}
}
