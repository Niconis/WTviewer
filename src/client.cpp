#include "codec.hpp"
#include "live.hpp"
#include "version.h"

namespace wt {
// Each worker owns its connection and contacts only the game's local port.
// Decode each reply once and retain only the viewer's telemetry fields.
DWORD LocalClient::get(size_t channel,DWORD& status,S& body,const std::atomic_bool& stop) {
    if(!session) {
        session.reset(WinHttpOpen(L"WTviewer/" WT_VERSION,WINHTTP_ACCESS_TYPE_NO_PROXY,nullptr,nullptr,0));
        if(!session || !WinHttpSetTimeouts(session.get(),350,500,500,600)) return GetLastError();
    }
    if(!connection) {
        connection.reset(WinHttpConnect(session.get(),L"127.0.0.1",8111,0));
        if(!connection) return GetLastError();
    }
    const auto path=wide(endpoints[channel].path);
    Handle request(WinHttpOpenRequest(connection.get(),L"GET",path.c_str(),nullptr,
        WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_REFRESH));
    DWORD disable=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_AUTHENTICATION|WINHTTP_DISABLE_COOKIES;
    DWORD size=sizeof(status);
    if(!request || !WinHttpSetOption(request.get(),WINHTTP_OPTION_DISABLE_FEATURE,&disable,sizeof(disable)) ||
       !WinHttpSendRequest(request.get(),nullptr,0,nullptr,0,0,0)) return GetLastError();
    if(stop) return ERROR_OPERATION_ABORTED;
    if(!WinHttpReceiveResponse(request.get(),nullptr) ||
       !WinHttpQueryHeaders(request.get(),WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
            nullptr,&status,&size,nullptr)) return GetLastError();
    if(status!=200) return 0;
    const auto deadline=ticks()+3000;
    char buffer[8192];
    for(;;) {
        if(stop) return ERROR_OPERATION_ABORTED;
        DWORD bytes=0;
        if(!WinHttpReadData(request.get(),buffer,sizeof(buffer),&bytes)) return GetLastError();
        if(!bytes) return 0;
        if(body.size()+bytes>1048576) return ERROR_FILE_TOO_LARGE;
        if(ticks()>deadline) return ERROR_TIMEOUT;
        body.append(buffer,bytes);
    }
}
Event responseEvent(size_t channel,Ms t,DWORD status,DWORD error,const S& body) {
    Event e;
    if(!error && status==200) {
        auto data=Json::parse(body,nullptr,false);
        if(data.is_object()) e=channel==2?mapStatus(t,data):decode(t,channel==1,data);
        else e.health=Health::malformed;
    } else e.health=Health::unavailable;
    e.t=t; e.status=status; e.error=error;
    e.indicators=channel==1; e.mapInfo=channel==2;
    return e;
}
Event LocalClient::poll(size_t channel,const std::atomic_bool& stop) {
    DWORD status=0;
    S body;
    const auto start=ticks();
    const auto error=get(channel,status,body,stop);
    const auto arrived=ticks();
    if(error) {connection.reset();session.reset();}
    Event e=responseEvent(channel,arrived,status,error,body);
    e.request=arrived-start;
    return e;
}
}
