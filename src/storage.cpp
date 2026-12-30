#include "codec.hpp"
#include "session.hpp"

namespace wt {
namespace {
bool realPath(const fs::path& path,bool directory,bool& error) {
    const auto attr=GetFileAttributesW(path.c_str());
    if(attr==INVALID_FILE_ATTRIBUTES) {
        DWORD code=GetLastError();
        if(code!=ERROR_FILE_NOT_FOUND && code!=ERROR_PATH_NOT_FOUND) error=true;
        return false;
    }
    if((attr&FILE_ATTRIBUTE_REPARSE_POINT)!=0) { error=true; return false; }
    return ((attr&FILE_ATTRIBUTE_DIRECTORY)!=0)==directory;
}
bool flightLog(const fs::path& file,bool& error) {
    if(_wcsicmp(file.extension().c_str(),L".jsonl")!=0) return false;
    auto stem=file.stem().wstring();
    for(const auto* prefix:{L"flight_",L"trace8111_"})
        if(stem.find(prefix)==0) {stem.erase(0,wcslen(prefix)); break;}
    if(stem.size()==19 && stem[8]==L'_' && stem[15]==L'_' &&
       std::count(stem.begin(),stem.end(),L'_')==2 && stem.find_first_not_of(L"0123456789_")==W::npos)
        return true;
    // Recognize renamed flight logs without treating other JSONL documents as logs.
    std::ifstream input(file,std::ios::binary);
    if(!input) { error=true; return false; }
    char line[8192];
    for(int i=0;i<10 && input.getline(line,sizeof(line));++i) {
        auto j=Json::parse(line,nullptr,false);
        if(!j.is_object()) continue;
        auto endpoint=j.find("endpoint");
        if(j.contains("elapsed_ms") && endpoint!=j.end() &&
           (*endpoint=="/state" || *endpoint=="/indicators")) return true;
    }
    return false;
}
}
fs::path Session::logDirectory() const {
    if(home.empty()) throw std::runtime_error("missing program directory");
    auto dir=home/L"logs";
    fs::create_directories(dir);
    return dir;
}
LogList Session::listLogs() const {
    LogList list;
    if(home.empty()) return list;
    auto add=[&](const fs::path& path,bool temp) {
        if(!realPath(path,false,list.incomplete) || (!temp && !flightLog(path,list.incomplete))) return;
        std::error_code ec;
        const auto bytes=fs::file_size(path,ec);
        if(ec) {list.incomplete=true;return;}
        list.bytes+=bytes;
        list.files.push_back(path);
        if(temp) ++list.temporary;
    };
    if(realPath(home/L"cache",true,list.incomplete)) {
        add(previous,true);
        if(!recording()) add(current,true);
    }
    const auto dir=home/L"logs";
    if(realPath(dir,true,list.incomplete)) {
        std::error_code ec;
        for(fs::directory_iterator it(dir,ec),end; !ec && it!=end;it.increment(ec))
            add(it->path(),false);
        if(ec) list.incomplete=true;
    }
    std::sort(list.files.begin(),list.files.end());
    return list;
}
Cleanup Session::clearLogs(const LogList& confirmed) {
    // Re-enumerate the two known locations, never accept paths from the caller.
    auto list=listLogs();
    if(list.files!=confirmed.files || list.bytes!=confirmed.bytes) return {0,0,true};
    Cleanup result;
    for(const auto& file:list.files) {
        bool error=false;
        if(!realPath(file.parent_path(),true,error) || !realPath(file,false,error) ||
           !DeleteFileW(file.c_str())) ++result.failed;
        else ++result.removed;
    }
    std::error_code ec;
    ready=fs::is_regular_file(previous,ec);
    if(!ready) {durationMs=0; justFinished=false;}
    return result;
}
}
