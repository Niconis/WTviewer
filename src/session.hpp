#pragma once
#include "recording.hpp"

namespace wt {
struct LogList {
    std::vector<fs::path> files;
    uintmax_t bytes=0;
    size_t temporary=0;
    bool incomplete=false;
};
struct Cleanup {
    size_t removed=0, failed=0;
    bool changed=false;
};
// Only live events enter this object, even while the user views a replay.
class Session {
    fs::path home,current,previous;
    Recorder writer;
    Event type;
    Ms lastMap=-1, lastResponse=-1, noMapSince=-1, inactiveSince=-1;
    Ms lastGood=-1, base=0, lastWritten=0;
    std::array<Ms,2> deadlines{{-1,-1}};
    bool activeMap=false, failed=false;
    void append(const Event& e);
    void finish();
    void fail();
public:
    bool hangar=false, ready=false, justFinished=false, writeError=false;
    unsigned mapResponses=0;
    Ms durationMs=0;
    void init(const fs::path& directory);
    void feed(const Event& e);
    void tick(Ms now);
    bool recording() const {return writer.on();}
    fs::path savePrevious();
    fs::path logDirectory() const;
    LogList listLogs() const;
    Cleanup clearLogs(const LogList& confirmed);
    ~Session();
};
}
