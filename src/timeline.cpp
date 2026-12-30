#include "timeline.hpp"

namespace wt {
void Timeline::add(const Event& e) {
    unsigned payload=0;
    if(e.ok() && e.indicators) {
        if(types.empty() || types.back().model!=e.model || types.back().calibrated!=e.calibrated || types.back().seed!=e.seed)
            types.push_back({e.model,e.calibrated,e.seed});
        payload=unsigned(types.size()-1);
    } else if(e.ok()) {
        payload=store(e);
    }
    events.push_back({e.t,payload,e.health,e.indicators});
}
Event Timeline::event(size_t i) const {
    const auto& index=events[i];
    Event result;
    result.t=index.t; result.health=index.health; result.indicators=index.indicators;
    if(!result.ok()) return result;
    if(index.indicators) {
        const auto& type=types[index.payload];
        result.seed=type.seed; result.model=type.model; result.calibrated=type.calibrated;
    } else {
        restore(index.payload,result);
    }
    return result;
}
void Timeline::prepare(const std::atomic_bool* cancel) {
    if(cancel && cancel->load()) return;
    auto earlier=[](const Index& a,const Index& b){return a.t<b.t;};
    if(!std::is_sorted(events.begin(),events.end(),earlier))
        std::stable_sort(events.begin(),events.end(),earlier);
    points.clear(); checkpoints.clear();
    points.reserve(std::count_if(events.begin(),events.end(),[](const Index& e){return !e.indicators;}));
    checkpoints.reserve(events.size()/checkpointStep+1);
    Flight f;
    for(size_t i=0;i<events.size();++i) {
        if(cancel && cancel->load()) return;
        if(i%checkpointStep==0) checkpoints.push_back(f);
        auto e=event(i);
        end=std::max(end,e.t);
        auto before=f.state;
        f.push(e);
        if(!e.indicators || before!=f.state)
            points.push_back({e.t,f.v,f.state==Status::Flying,before!=Status::Flying});
    }
}
void Timeline::advance(Flight& f,size_t& cursor,Ms time,const std::function<void(const Event&)>& step) const {
    while(cursor<events.size() && events[cursor].t<=time) {
        auto e=event(cursor++);
        f.push(e);
        if(step) step(e);
    }
    f.refreshWep(time);
}
void Timeline::seek(Flight& f,size_t& cursor,Ms time) const {
    auto next=std::upper_bound(events.begin(),events.end(),time,[](Ms t,const auto& e){return t<e.t;});
    const size_t count=size_t(next-events.begin());
    const size_t index=count?(count-1)/checkpointStep:0;
    cursor=index*checkpointStep;
    f=checkpoints.empty()?Flight{}:checkpoints[index];
    advance(f,cursor,time);
}
}
