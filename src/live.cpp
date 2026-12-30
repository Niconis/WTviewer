#include "live.hpp"
namespace wt {
unsigned long long PollSchedule::begin(Clock::time_point now) {
    due=now+std::chrono::milliseconds(fallbackMs);
    return ++started;
}
bool PollSchedule::finish(unsigned long long serial,bool success,Clock::time_point normal,Clock::time_point now) {
    if(serial<=finished) return false; // A late response must not overwrite a newer one.
    finished=serial;
    if(serial==started) {
        if(success) { failures=0; due=normal; }
        else {
            due=now+std::chrono::milliseconds(retryDelayMs(failures));
            if(failures<5) ++failures;
        }
    }
    return true;
}
Live::Live() {
    try {
        for(size_t i=0;i<threads.size();++i) threads[i]=std::thread(&Live::worker,this,i==4?2:i%2);
    }
    catch(...) {
        stop();
        for(auto& t:threads) if(t.joinable()) t.join();
        throw;
    }
}
void Live::stop() {
    { std::lock_guard lock(mutex); done=true; }
    wake.notify_all();
}
Live::~Live() {
    stop();
    for(auto& t:threads) t.join();
}
void Live::enable(bool active) {
    { std::lock_guard lock(mutex); enabled=active; epoch++; pending.clear(); schedules={}; }
    wake.notify_all();
}
Event mapStatus(Ms t,const Json& data) {
    Event a; a.t=t; a.mapInfo=true; a.health=Health::malformed;
    if(data.is_object()) {
        auto valid=data.find("valid");
        if(valid!=data.end() && valid->is_boolean()) a.health=*valid==true?Health::online:Health::inactive;
        else if(valid==data.end() && data.contains("map_min") && data.contains("map_max")) a.health=Health::online;
    }
    return a;
}
void Live::worker(size_t channel) {
    LocalClient client;
    std::unique_lock lock(mutex);
    auto& schedule=schedules[channel];
    for(;;) {
        wake.wait(lock,[&]{return enabled || done;});
        if(done) return;
        const auto start=Clock::now();
        const auto due=schedule.due;
        if(start<due) { wake.wait_until(lock,due); continue; }
        const auto version=epoch;
        const bool fallback=schedule.inFlight();
        const auto serial=schedule.begin(start);
        lock.unlock();
        Event a;
        try {
            a=client.poll(channel,done);
        } catch(...) {
            a=responseEvent(channel,ticks(),0,ERROR_GEN_FAILURE,{});
        }
        a.fallback=fallback;
        const auto normal=start+std::chrono::milliseconds(endpoints[channel].intervalMs);
        lock.lock();
        if(done) return;
        if(version!=epoch || !schedule.finish(serial,receivedData(a.health),normal,Clock::now())) continue;
        if(pending.size()>=600) pending.erase(pending.begin(),pending.begin()+2);
        pending.push_back(std::move(a));
        wake.notify_all();
    }
}
std::vector<Event> Live::take() {
    std::vector<Event> batch;
    { std::lock_guard lock(mutex); batch.swap(pending); }
    std::stable_sort(batch.begin(),batch.end(),[](auto& a,auto& b){return a.t<b.t;});
    return batch;
}
}
