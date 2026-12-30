#include "timeline.hpp"
#include <cstring>

namespace wt {
namespace {
// Private in-memory format. Only the writer below creates these records.
// Missing, integers -1..252, and a full double use tags 0, 1..254, and 255.
using Byte=unsigned char;
using Block=std::vector<Byte>;
constexpr size_t blockSize=64*1024;
void put(Block& block,Num value) {
    if(!value) {
        block.push_back(0);
    } else if(*value>=-1 && *value<=252 && int(*value)==*value &&
              (*value!=0 || !std::signbit(*value))) {
        block.push_back(Byte(int(*value)+2));
    } else {
        block.push_back(255);
        const auto offset=block.size();
        block.resize(offset+sizeof(double));
        std::memcpy(block.data()+offset,&*value,sizeof(double));
    }
}
Num getReading(const Byte*& p) {
    const int tag=*p++;
    if(!tag) return {};
    if(tag!=255) return double(tag-2);
    double value;
    std::memcpy(&value,p,sizeof(value));
    p+=sizeof(value);
    return value;
}
}

unsigned Timeline::store(const Event& e) {
    if(e.engines.size()>128 || (!e.engines.empty() &&
       (e.engines.begin()->first<1 || e.engines.rbegin()->first>128)))
        throw std::invalid_argument("engine ID outside telemetry range");
    // Keep each record contiguous and avoid reallocating earlier flight data.
    const size_t worstCase=(Energy+2+5+MotorCount*e.engines.size())*(1+sizeof(double))
                           +1+e.engines.size();
    if(blocks.empty() || blocks.back().size()+worstCase>blockSize) {
        blocks.emplace_back();
        blocks.back().reserve(blockSize);
    }
    auto& block=blocks.back();
    states.push_back({unsigned(blocks.size()-1),unsigned(block.size())});
    for(int i=0;i<Energy;++i) put(block,e.values[i]);
    put(block,e.values[Wep]);
    put(block,e.values[Flaps]);
    const auto& t=e.tanks;
    for(double v:{t.mainCapacity,t.capacity,t.mass,t.second,t.third}) put(block,v);
    // The decoder accepts engine IDs 1..128, each at most once.
    block.push_back(Byte(e.engines.size()));
    for(const auto& [id,m]:e.engines) {
        block.push_back(Byte(id));
        for(auto value:m) put(block,value);
    }
    return unsigned(states.size()-1);
}

void Timeline::restore(unsigned payload,Event& e) const {
    const auto pos=states[payload];
    const Byte* p=blocks[pos.block].data()+pos.offset;
    for(int i=0;i<Energy;++i) e.values[i]=getReading(p);
    e.values[Wep]=getReading(p);
    e.values[Flaps]=getReading(p);
    auto& t=e.tanks;
    for(auto field:{&t.mainCapacity,&t.capacity,&t.mass,&t.second,&t.third})
        *field=*getReading(p);
    for(int count=*p++;count>0;--count) {
        auto& m=e.engines[*p++];
        for(auto& value:m) value=getReading(p);
    }
}
}
