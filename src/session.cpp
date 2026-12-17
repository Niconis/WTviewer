#include "session.hpp"

namespace wt {
void Session::init(const fs::path& directory) {
    home=directory;
    previous=home/L"cache"/L"previous.jsonl";
    current=home/L"cache"/L"current.jsonl.part";
    std::error_code ec;
    ready=fs::is_regular_file(previous,ec);
}
Session::~Session() {
    // An unfinished flight must never replace the last completed one.
    if(!writer.on()) return;
    try {writer.stop(lastGood);} catch(...) {}
    std::error_code ec; fs::remove(current,ec);
}
void Session::fail() {
    writeError=failed=true;
    if(writer.on()) try {writer.stop(lastGood);} catch(...) {}
}
void Session::finish() {
    if(writer.on()) {
        try {
            writer.stop(lastWritten);
            // Both files live in the same directory. Publish only a closed,
            // complete recording, keeping the previous file on any failure.
            if(MoveFileExW(current.c_str(),previous.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) {
                ready=justFinished=true;
                durationMs=lastGood-base;
            } else writeError=true;
        } catch(...) { fail(); }
    }
    lastGood=-1; type={}; failed=false; deadlines={-1,-1};
    inactiveSince=-1;
}
fs::path Session::savePrevious() {
    if(!ready) throw std::runtime_error("No previous flight");
    const auto dir=logDirectory();
    auto dest=dir/(stamp()+".jsonl");
    // Never replace a permanent log. A failed save leaves the button usable.
    if(!MoveFileExW(previous.c_str(),dest.c_str(),MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("Cannot save previous flight");
    ready=false; durationMs=0;
    return dest;
}
void Session::append(const Event& e) {
    if(!writer.on()) return;
    writer.add(e);
    lastWritten=e.t;
    deadlines[e.indicators]=e.ok()?e.t+staleMs:-1;
}
void Session::tick(Ms now) {
    // A vehicle can disappear while the player respawns in the same match.
    // Use a sustained inactive state only when no map signal is available.
    const bool mapRecent=lastMap>=0 && now-lastMap<2500;
    if(!mapRecent && inactiveSince>=0 && now-inactiveSince>=5000) {
        finish(); hangar=true;
    }
    if(!mapRecent && now-std::max(lastMap,lastResponse)>=staleMs) hangar=false;
    if(!mapRecent && lastGood>=0 && now-lastResponse>=30000) finish();
    if(!writer.on()) return;
    try {
        for(int i=0;i<2;i++) {
            int k=deadlines[0]<0 || (deadlines[1]>=0 && deadlines[1]<deadlines[0])?1:0;
            if(deadlines[k]<0 || deadlines[k]>now) break;
            Event gap; gap.t=deadlines[k]; gap.indicators=k!=0; gap.health=Health::unavailable;
            append(gap);
        }
    } catch(...) {fail();}
}
void Session::feed(const Event& e) {
    tick(e.t);
    if(!receivedData(e.health)) return;
    if(e.mapInfo) {
        ++mapResponses;
        lastMap=e.t; activeMap=e.ok();
        if(activeMap) {
            noMapSince=-1; hangar=false;
        } else {
            if(noMapSince<0) noMapSince=e.t;
            // A single bad map snapshot during active flight isn't a boundary.
            if(lastGood<0 || e.t-noMapSince>=400 || inactiveSince>=0) {
                if(!hangar || lastGood>=0) finish();
                hangar=true;
            }
        }
        return;
    }
    if(!e.indicators) lastResponse=e.t;
    const bool mapRecent=lastMap>=0 && e.t-lastMap<2500;
    if(!e.indicators && e.parkedPreview && (!mapRecent || !activeMap)) {
        if(!hangar || lastGood>=0) finish();
        hangar=true; return;
    }
    if(mapRecent && !activeMap) return;
    if(e.indicators) {
        if(hangar) return;
        // Keep timeout tracking live, but avoid writing the same model and
        // calibration ten times per second. Always record a recovery.
        if(writer.on() && deadlines[1]>=0 && e.ok() && type.ok() &&
           type.model==e.model && type.calibrated==e.calibrated) {
            type.t=e.t; deadlines[1]=e.t+staleMs;
            return;
        }
        type=e;
    } else if(e.ok()) {
        hangar=false; inactiveSince=-1;
    } else {
        if(inactiveSince<0) inactiveSince=e.t;
        if(!mapRecent && lastGood<0) hangar=true;
    }
    if(hangar) return;
    const bool flightData=!e.indicators && e.ok() &&
        (e.values[IAS] || e.values[TAS] || (e.values[Alt] && !e.engines.empty()));
    if(flightData) lastGood=e.t;
    if(home.empty() || failed) return;
    try {
        if(!writer.on()) {
            if(!flightData) return;
            fs::create_directories(current.parent_path());
            // Only the private, incomplete scratch file may be recycled.
            if(fs::is_regular_file(current)) fs::remove(current);
            Layout full; full.full();
            writer.start(current,e.t,full); base=e.t;
            if(type.ok() && e.t-type.t<staleMs) {
                Event first=type; first.t=e.t; append(first);
            }
        }
        append(e);
    } catch(...) {fail();}
}
}
