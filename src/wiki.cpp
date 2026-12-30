#include "core.hpp"

namespace wt {
namespace {
constexpr WikiPerformance wikiTable[]={
#include "wiki_data.inc"
};
}
const WikiPerformance* wikiPerformance(const S& model) {
    if(model.empty()) return nullptr;
    S key=model;
    for(char& c:key) if(c>='A' && c<='Z') c=char(c-'A'+'a');
    if(key=="p-51h-5-na" || key=="p-51h" || key=="p51h" || key=="p51h-5-na")
        key="p-51h-5_na";
    const auto it=std::lower_bound(std::begin(wikiTable),std::end(wikiTable),key,
        [](const WikiPerformance& entry,const S& id){return entry.id<id;});
    return it!=std::end(wikiTable) && it->id==key?it:nullptr;
}

std::array<W,5> WikiPerformance::readings(bool imperial) const {
    auto measure=[imperial](double n,Field field)->W {
        if(n<0) return L"—";
        return fixed(n*(imperial?spec[field].factor:1.))+L" "+unit(field,imperial);
    };
    auto decimal=[](double n){return fixed(n,n==std::round(n)?0:1);};
    return {measure(speedKmh,TAS),measure(speedAltitudeM,Alt),measure(ceilingM,Alt),
            turnSeconds>0?decimal(turnSeconds)+L" s":L"—",
            positiveG>0?L"≈ "+decimal(negativeG)+L" / +"+decimal(positiveG):L"—"};
}
}
