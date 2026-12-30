#pragma once
#include "core.hpp"
#include <winhttp.h>
#include <thread>
#include <mutex>
#include <condition_variable>
namespace wt {
struct Endpoint { const char* path; int intervalMs; };
inline constexpr Endpoint endpoints[]={{"/state",100},{"/indicators",100},{"/map_info.json",500}};
Event responseEvent(size_t channel,Ms t,DWORD status,DWORD error,const S& body);
class LocalClient {
    struct CloseHttp { void operator()(void* h) const {WinHttpCloseHandle(h);} };
    using Handle=std::unique_ptr<void,CloseHttp>;
    Handle session,connection;
    DWORD get(size_t channel,DWORD& status,S& body,const std::atomic_bool& stop);
public:
    Event poll(size_t channel,const std::atomic_bool& stop);
};
inline constexpr int fallbackMs=350;
// A short initial retry, then back off when the game is unavailable.
inline constexpr int retryDelayMs(unsigned failures) {
    return std::min(1000,50<<std::min(failures,5u));
}
// Shared by two workers on one endpoint. Normally only one request is in
// flight. If it stalls, the other worker can collect a newer snapshot.
struct PollSchedule {
    Clock::time_point due{};
    unsigned long long started=0,finished=0;
    unsigned failures=0;
    bool inFlight() const { return started!=finished; }
    unsigned long long begin(Clock::time_point now);
    bool finish(unsigned long long serial,bool success,Clock::time_point normal,Clock::time_point now);
};
class Live {
    std::mutex mutex;
    std::condition_variable wake;
    bool enabled=false;
    std::atomic_bool done{false};
    unsigned epoch=0;
    std::vector<Event> pending;
    std::array<PollSchedule,3> schedules{};
    std::array<std::thread,5> threads;
    void worker(size_t channel);
public:
    Live();
    ~Live();
    void stop();
    void enable(bool active);
    std::vector<Event> take();
};
Event mapStatus(Ms t,const Json& data);
}
