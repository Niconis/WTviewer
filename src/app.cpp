#include "app.hpp"
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <psapi.h>
#include <shobjidl.h>
#include <wrl/client.h>

namespace wt {
static App* app;
static constexpr DWORD style=WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
static constexpr wchar_t title[]=L"WTviewer  ·  飞行仪表";
static constexpr wchar_t winClass[]=L"WTviewer.Control.1";
static constexpr wchar_t hudClass[]=L"WTviewer.Overlay.1";
static LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    auto& a=*app;
    const bool overlay=h==a.hud;
    try {
        if(overlay) {
            switch(msg) {
            case WM_NCHITTEST: return a.locked?HTTRANSPARENT:HTCLIENT;
            case WM_MOUSEACTIVATE:return MA_NOACTIVATE;
            case WM_LBUTTONDOWN:
                if(!a.locked) {
                    GetCursorPos(&a.origin); a.origin.x-=a.hudRect.left; a.origin.y-=a.hudRect.top;
                    a.draggingHud=true; SetCapture(h);
                }
                return 0;
            case WM_MOUSEMOVE:
                if(a.draggingHud && (w&MK_LBUTTON)) {
                    POINT p{}; GetCursorPos(&p);
                    auto& layout=a.layout();
                    const auto& r=a.anchor;
                    layout.x=std::clamp(double(p.x-a.origin.x-r.left)/std::max(1L,r.right-r.left-a.hudBuffer.width),0.,1.);
                    layout.y=std::clamp(double(p.y-a.origin.y-r.top)/std::max(1L,r.bottom-r.top-a.hudBuffer.height),0.,1.);
                    a.hudDirty=true; a.updateHud();
                }
                return 0;
            case WM_LBUTTONUP:ReleaseCapture();return 0;
            case WM_CAPTURECHANGED:if(a.draggingHud) {a.draggingHud=false; a.save();} return 0;
            case WM_RBUTTONUP:if(!a.locked) a.toggleEdit(); return 0;
            case WM_CLOSE:PostMessageW(a.main,WM_CLOSE,0,0);return 0;
            }
            return DefWindowProcW(h,msg,w,l);
        }
        if(h!=a.main) return DefWindowProcW(h,msg,w,l);
        int x=int(GET_X_LPARAM(l)/a.scale), y=int(GET_Y_LPARAM(l)/a.scale);
        switch(msg) {
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:a.paint();return 0;
        case WM_SIZE:
            if(w==SIZE_MINIMIZED) a.windowBuffer.release();
            break;
        case WM_TIMER:a.tick();return 0;
        case WM_HOTKEY: a.toggleHud();return 0;
        case WM_DISPLAYCHANGE:a.reposition(GetDpiForWindow(h));a.hudDirty=true;return 0;
        case WM_DPICHANGED:a.reposition(LOWORD(w),reinterpret_cast<RECT*>(l));return 0;
        case WM_MOUSEMOVE: {
            if(a.scrubbing) { a.scrub(x); return 0; }
            a.mouseX=x; a.mouseY=y;
            TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,h,0}; TrackMouseEvent(&t);
            InvalidateRect(h,nullptr,FALSE);return 0;
        }
        case WM_MOUSELEAVE:a.mouseX=a.mouseY=-1;InvalidateRect(h,nullptr,FALSE);return 0;
        case WM_SETCURSOR:
            if(LOWORD(l)==HTCLIENT) for(auto& hit:a.hits) if(hit.b.has(a.mouseX,a.mouseY)) {
                SetCursor(LoadCursorW(nullptr,IDC_HAND));return TRUE;
            }
            break;
        case WM_LBUTTONDOWN:
            if(a.page==Review && a.mode!=Real && track.has(x,y)) {
                a.scrubbing=true; SetCapture(h); a.scrub(x);return 0;
            }
            for(auto it=a.hits.rbegin();it!=a.hits.rend();++it) if(it->b.has(x,y)) {
                auto fn=it->click;
                fn(); InvalidateRect(h,nullptr,FALSE); a.hudDirty=true; break;
            }
            return 0;
        case WM_LBUTTONUP:if(a.scrubbing) ReleaseCapture();return 0;
        case WM_CAPTURECHANGED:a.scrubbing=false;return 0;
        case WM_KEYDOWN:
            if(l & (1LL<<30)) return 0;
            if(w==VK_ESCAPE && !a.locked) a.toggleEdit();
            if(w==VK_ESCAPE) a.confirmClear=false;
            if(w==VK_SPACE && a.mode!=Real) {
                if(a.time==a.tape.end) a.replay(0);
                a.paused=!a.paused;
            }
            if(w=='R' && a.mode!=Real) {a.replay(0);a.paused=false;}
            if(w==VK_F1) a.openSettings(PreferencesPage::Diagnostics);
            InvalidateRect(h,nullptr,FALSE);return 0;
        case WM_CLOSE:
            if(a.closing.exchange(true)) return 0;
            KillTimer(h,1);
            a.live.stop();
            if(a.recorder.on()) a.recording();
            a.save(); UnregisterHotKey(h,1);
            DestroyWindow(a.hud); DestroyWindow(h);return 0;
        case WM_DESTROY:a.closing=true; a.live.stop(); PostQuitMessage(0);return 0;
        }
    } catch(const std::exception&) { a.report(L"操作失败，请检查文件、目录权限或可用内存"); }
    return DefWindowProcW(h,msg,w,l);
}
void App::reposition(UINT dpi,RECT* suggested) {
    RECT current{}; GetWindowRect(main,&current);
    RECT pos=suggested?*suggested:current;
    MONITORINFO mi{}; mi.cbSize=sizeof(mi);
    GetMonitorInfoW(MonitorFromRect(&pos,MONITOR_DEFAULTTONEAREST),&mi);
    auto r=mi.rcWork;
    int w=r.right-r.left,h=r.bottom-r.top;
    scale=std::max(.45f,std::min({dpi/96.f,(w-30)/float(width),(h-72)/float(height)}));
    RECT fit{0,0,LONG(std::ceil(width*scale)),LONG(std::ceil(height*scale))};
    AdjustWindowRectExForDpi(&fit,style,FALSE,0,dpi);
    LONG fw=fit.right-fit.left,fh=fit.bottom-fit.top;
    LONG x=r.left+(w-fw)/2,y=r.top+(h-fh)/2;
    if(suggested) {
        x=std::clamp(pos.left,r.left,std::max(r.left,r.right-fw));
        y=std::clamp(pos.top,r.top,std::max(r.top,r.bottom-fh));
    }
    SetWindowPos(main,nullptr,x,y,fw,fh,SWP_NOZORDER|SWP_NOACTIVATE);
    InvalidateRect(main,nullptr,FALSE);
}
void App::init(HINSTANCE instance,int show) {
    app=this;
    wchar_t name[32768]{};
    GetModuleFileNameW(nullptr,name,DWORD(std::size(name)));
    home=fs::path(name).parent_path();
    SetCurrentDirectoryW(home.c_str());
    config=home/L"profiles.json";
    if(!autoTest) session.init(home);
    if(!autoTest) try { prefs.load(config); }
    catch(...) {
        std::error_code ec; configSafe=!fs::exists(config,ec) && !ec;
        report(configSafe?L"配置损坏，已保留 .broken 备份并恢复默认值":L"配置无法读取，本次禁用自动保存",12000);
    }
    WNDCLASSEXW wc{}; wc.cbSize=sizeof(wc);
    wc.hInstance=instance; wc.lpfnWndProc=proc; wc.lpszClassName=winClass;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(101));
    wc.hIconSm=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(101),IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_SHARED));
    RegisterClassExW(&wc);
    wc.lpszClassName=hudClass; wc.hCursor=LoadCursorW(nullptr,IDC_SIZEALL);
    RegisterClassExW(&wc);
    main=CreateWindowExW(0,winClass,title,style,CW_USEDEFAULT,CW_USEDEFAULT,900,620,nullptr,nullptr,instance,nullptr);
    hud=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,
        hudClass,L"WTviewer HUD",WS_POPUP,0,0,1,1,nullptr,nullptr,instance,nullptr);
    if(!main || !hud) throw std::runtime_error("window");
    BOOL dark=TRUE;
    DwmSetWindowAttribute(main,20,&dark,sizeof(dark));
    COLORREF caption=RGB(16,21,29); DwmSetWindowAttribute(main,35,&caption,sizeof(caption));
    reposition(GetDpiForWindow(main));
    if(!autoTest) hotkey=RegisterHotKey(main,1,MOD_ALT|MOD_CONTROL|MOD_NOREPEAT,'H')!=FALSE;
    if(!hotkey) report(L"Ctrl + Alt + H 已被占用，请用下方按钮切换仪表",10000);
    if(!autoTest) ShowWindow(main,show==SW_HIDE?SW_SHOWNOACTIVATE:show);
    else fs::create_directories(home/L"validation");
    lastTick=testStart=ticks();
    live.enable(true);
    SetTimer(main,1,25,nullptr);
}
void App::report(W msg,Ms hold) {
    notice=std::move(msg); noticeUntil=ticks()+hold;
    if(main) InvalidateRect(main,nullptr,FALSE);
}
void App::save() {
    if(!configSafe || autoTest) return;
    try { prefs.save(config); } catch(...) {report(L"无法写入 profiles.json，请检查目录权限");}
}
void App::changed() {
    hudDirty=true; save();
}
W App::status() const {
    switch(flight.state) {
    case Status::Flying:return mode==Real?(stateDelayed?L"更新延迟":L"实时连接"):paused?L"已暂停":L"播放中";
    case Status::Waiting:return L"等待有效飞行数据";
    case Status::Hangar:return L"未进入游戏";
    case Status::Lost:return L"数据中断";
    default:return L"服务未连接";
    }
}
void App::toggleEdit() {
    locked=!locked; prefs.visible=true;
    auto ex=GetWindowLongPtrW(hud,GWL_EXSTYLE);
    SetWindowLongPtrW(hud,GWL_EXSTYLE,locked?(ex|WS_EX_TRANSPARENT):(ex&~LONG_PTR(WS_EX_TRANSPARENT)));
    SetWindowPos(hud,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_FRAMECHANGED);
    hudDirty=true;updateAnchor();updateHud();save();
}
void App::toggleHud() {
    if(!locked) toggleEdit();
    prefs.visible=!prefs.visible; save(); hudDirty=true; updateHud();
    InvalidateRect(main,nullptr,FALSE);
}
void App::syncSession() {
    if(session.writeError) {
        session.writeError=false;
        report(L"暂存日志失败，请检查磁盘空间和 cache 目录权限",10000);
    }
    if(session.justFinished) {
        session.justFinished=false;
        if(page==Settings && section==PreferencesPage::Storage) openSettings(section);
        report(L"上一段飞行日志已暂存，可在飞行仪表中保存");
    }
    if(session.hangar) {
        manualModel.clear();
        detectedModel.clear();
        detectedAt=manualAt=-1;
    }
    if(mode!=Real || session.hangar==(flight.state==Status::Hangar)) return;
    flight={}; recent.clear(); editingLimits.clear(); enginePage=0;
    flight.state=session.hangar?Status::Hangar:Status::Waiting;
    stateDelayed=false; hudDirty=true;
    if(session.hangar && recorder.on()) recording();
}
void App::savePrevious() {
    if(!session.ready) {report(L"暂无已结束的飞行日志"); return;}
    try {
        auto file=session.savePrevious();
        report(L"已保存到 logs / "+file.filename().wstring(),6000);
    } catch(...) {report(L"保存失败，暂存日志已保留，请检查 logs 目录权限",10000);}
}
// Feed the effective ID to both recorders and the live flight. Keep link
// diagnostics independent of this local event, even when /indicators is down.
void App::publishModel(const S& id,Ms now) {
    Event type;
    type.indicators=true; type.t=now; type.health=Health::online; type.model=id;
    if(prefs.white.count(id)) type.calibrated=prefs.white.at(id);
    session.feed(type);
    if(mode==Real && !session.hangar) accept(type);
    manualAt=now;
}
void App::setModel(S id,Ms now) {
    if(mode!=Real || session.hangar) return;
    if(id.empty() && manualModel.empty()) return;
    expireLive(now);
    manualModel=std::move(id);
    if(!manualModel.empty()) publishModel(manualModel,now);
    else publishModel(detectedAt>=0 && now-detectedAt<staleMs?detectedModel:S{},now);
    hudDirty=true;
}
void App::process(const Event& raw) {
    // Check arrival times before publishing a local ID so gaps stay in order.
    if(mode==Real && !raw.mapInfo) expireLive(raw.t);
    if(raw.indicators && receivedData(raw.health)) {
        detectedAt=raw.t;
        detectedModel=raw.ok()?raw.model:S{};
    }
    // Refresh from the independent state stream when indicators never arrive.
    if(!manualModel.empty() && !raw.indicators && !raw.mapInfo && raw.ok() &&
       (raw.t-manualAt>=staleMs/2 || (mode==Real && flight.model!=manualModel)))
        publishModel(manualModel,raw.t);
    const bool overridden=raw.indicators && !manualModel.empty();
    Event calibrated;
    if(raw.indicators && prefs.white.count(raw.model)) {
        calibrated=raw;
        calibrated.calibrated=prefs.white.at(raw.model);
    }
    const Event& e=calibrated.indicators?calibrated:raw;
    if(!overridden) session.feed(e);
    syncSession();
    if(mode!=Real || e.mapInfo) return;
    auto& d=links[e.indicators];
    d.request=e.request; d.count++; d.health=e.health;
    if(e.fallback) ++d.fallbacks;
    if(!receivedData(e.health)) {
        // Only real snapshots and confirmed gaps reach the estimators, charts
        // and recorder. An explicit valid:false is still handled immediately.
        ++d.failures;
        d.error=e.health==Health::malformed?L"JSON 或 valid 异常":
            e.error?L"Windows "+std::to_wstring(e.error):L"HTTP "+std::to_wstring(e.status);
        return;
    }
    if(d.ok>=0) d.maxGap=std::max(d.maxGap,e.t-d.ok);
    d.ok=e.t;
    if(autoTest && !e.indicators) requests.push_back(e.request);
    if(session.hangar) {
        if(!e.indicators) pendingSample=e.t;
        return;
    }
    if(!overridden) accept(e);
}
bool App::expireLive(Ms now) {
    auto state=flight.timeout(now,false);
    auto type=manualModel.empty()?flight.timeout(now,true):std::nullopt;
    if(type && state && type->t<state->t) std::swap(state,type);
    auto expire=[&](const Event& e) {
        auto& d=links[e.indicators];
        ++d.gaps;
        if(receivedData(d.health)) {
            d.health=Health::unavailable;
            d.error=L"超过 1 秒未更新";
        }
        accept(e);
    };
    if(state) expire(*state);
    if(type) expire(*type);
    return state || type;
}
void App::accept(const Event& e) {
    auto previous=flight.state;
    auto id=flight.model;
    flight.push(e);
    if(id!=flight.model) {enginePage=0;editingLimits.clear(); }
    if(!e.indicators || previous!=flight.state) {
        recent.push_back({e.t,flight.v,flight.state==Status::Flying,previous!=Status::Flying});
        while(!recent.empty() && recent.front().t<e.t-61000) recent.pop_front();
        if(!e.indicators && receivedData(e.health)) pendingSample=e.t;
    }
    if(recorder.on()) try { recorder.add(e); }
    catch(...) { report(L"录制写入失败，已停止录制。请检查剩余空间",12000); }
}
void App::setMode(Mode m,Timeline data) {
    if(recorder.on()) recording();
    mode=m; flight={}; links={}; recent.clear(); enginePage=0; editingLimits.clear();
    pendingSample=-1; stateDelayed=false;
    tape=std::move(data); cursor=0; time=from=0; to=tape.end; paused=false;
    lastTick=ticks(); hudDirty=true; latencies.clear();
    if(m!=Real) {page=Review; replay(0);}
    else {page=Monitor;syncSession();}
}
void App::sample(int index) {
    exampleId=index; setMode(Demo,example(index));
}
void App::replay(Ms at) {
    time=std::clamp(at,0LL,tape.end);
    tape.seek(flight,cursor,time); lastTick=ticks();
    hudDirty=true; InvalidateRect(main,nullptr,FALSE);
}
void App::scrub(int x) {
    paused=true;
    replay(Ms(double(x-track.x)*double(tape.end)/track.w));
}
fs::path App::dialog(bool write,const wchar_t* label,const wchar_t* ext,W name,const fs::path& dir) {
    const auto init=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);
    struct Apartment {HRESULT hr; ~Apartment(){if(SUCCEEDED(hr)) CoUninitialize();}} apartment{init};
    using Microsoft::WRL::ComPtr;
    ComPtr<IFileDialog> picker;
    ComPtr<IShellItem> folder,file;
    const W pattern=W(L"*.")+ext;
    const COMDLG_FILTERSPEC filters[]={{label,pattern.c_str()},{L"全部文件",L"*.*"}};
    FILEOPENDIALOGOPTIONS options=0;
    // SetFolder overrides the shell's remembered directory on every log open.
    if(FAILED(init) ||
       FAILED(CoCreateInstance(write?CLSID_FileSaveDialog:CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&picker))) ||
       FAILED(picker->GetOptions(&options)) ||
       FAILED(picker->SetOptions(options|FOS_NOCHANGEDIR|FOS_PATHMUSTEXIST|FOS_FORCEFILESYSTEM|
           (write?FOS_OVERWRITEPROMPT:FOS_FILEMUSTEXIST))) ||
       FAILED(picker->SetFileTypes(dir.empty()?1:2,filters)) || FAILED(picker->SetDefaultExtension(ext)) ||
       (!name.empty() && FAILED(picker->SetFileName(name.c_str()))) ||
       (!dir.empty() && (FAILED(SHCreateItemFromParsingName(dir.c_str(),nullptr,IID_PPV_ARGS(&folder))) ||
                         FAILED(picker->SetFolder(folder.Get()))))) {
        report(L"无法打开文件选择窗口");return {};
    }
    if(!dir.empty()) picker->SetTitle(L"打开飞行日志");
    inDialog=true;
    HRESULT result=picker->Show(main);
    inDialog=false; hudDirty=true;
    if(result==HRESULT_FROM_WIN32(ERROR_CANCELLED)) return {};
    PWSTR selected=nullptr;
    if(FAILED(result) || FAILED(picker->GetResult(&file)) ||
       FAILED(file->GetDisplayName(SIGDN_FILESYSPATH,&selected))) {report(L"读取文件路径失败");return {};}
    fs::path path(selected);
    CoTaskMemFree(selected);
    return path;
}
void App::selectLog() {
    if(loading.valid()) return;
    fs::path dir;
    try {dir=session.logDirectory();}
    catch(...) {report(L"无法打开程序旁的 logs 文件夹，请检查目录权限");return;}
    auto path=dialog(false,L"飞行日志",L"jsonl",{},dir);
    if(path.empty()) return;
    opening=path;
    loading=std::async(std::launch::async,[this,path]{Timeline s;s.read(path,&closing);return s;});
    report(L"正在读取日志…",60000);
}
void App::exportCsv() {
    auto p=dialog(true,L"CSV 表格",L"csv",L"WTviewer_"+wide(stamp())+L".csv");
    if(p.empty()) return;
    try {
        if(_wcsicmp(p.extension().c_str(),L".csv")!=0) { report(L"请保存为 .csv 文件");return; }
        tape.csv(p,from,to,layout()); report(L"已导出 "+p.filename().wstring());
    } catch(...) {report(L"导出失败，请检查文件是否被占用或磁盘已满");}
}
void App::importLayout(bool write) {
    auto p=dialog(write,L"仪表布局",L"json",write?L"WT-layout.json":L"");
    if(p.empty()) return;
    try {
        if(write) {
            if(_wcsicmp(p.extension().c_str(),L".json")!=0 || !_wcsicmp(p.c_str(),config.c_str()))
                throw std::runtime_error("protected");
            saveLayout(p,layout());
        } else { layout()=loadLayout(p); changed(); }
        report(write?L"布局已导出":L"已应用到当前配置");
    } catch(...) {report(write?L"另存失败，请选择独立的 JSON 文件":L"布局格式不正确，原设置已保留");}
}
void App::recording() {
    try {
        if(recorder.on()) {
            recorder.stop(ticks()); report(L"已保存到 recordings / "+recordPath.filename().wstring(),6000);
        } else if(mode==Real) {
            auto dir=home/L"recordings"; fs::create_directories(dir);
            recordPath=dir/("flight_"+stamp()+".jsonl"); recordStart=ticks();
            recorder.start(recordPath,recordStart,layout());
            Event type; type.indicators=true;type.model=flight.model=="me-262c"?S{}:flight.model;type.t=recordStart;
            type.calibrated=flight.cooling.calibrated;
            type.seed=flight.wep.snapshot(recordStart);
            type.health=type.model.empty()?Health::inactive:Health::online;
            recorder.add(type);
            Event state; state.t=recordStart; state.values=flight.v; state.engines=flight.engines;
            state.tanks=flight.tanks;
            if(type.seed) state.values[Wep].reset();
            else if(state.values[Wep]) state.values[Wep]=flight.wep.remaining(recordStart);
            state.health=flight.state==Status::Flying?Health::online:Health::inactive;
            recorder.add(state);
            report(L"已开始录制，字段以开始时的布局为准");
        }
    } catch(...) {report(L"录制失败，请检查 recordings 的写入权限和空间",12000);}
}
void App::tick() {
    Ms now=ticks();
    if(loading.valid() && loading.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        try {
            auto s=loading.get(); source=opening; setMode(Log,std::move(s));
            if(tape.bad) report((tape.truncated?W(L"日志末行截断，"):W(L"部分行异常，"))+L"已跳过 "+std::to_wstring(tape.bad)+L" 行",12000);
            else report(L"已载入 "+source.filename().wstring());
        } catch(...) {report(L"无法打开日志，请选择包含自机读数的 JSONL 文件",8000);}
    }
    now=ticks();
    // Keep the live journal independent of whichever tape is being viewed.
    auto batch=live.take();
    for(auto& e:batch) process(e);
    session.tick(now);
    syncSession();
    bool refresh=false;
    if(mode==Real) {
        refresh=expireLive(now) || !batch.empty();
        bool delayed=flight.state==Status::Flying && now-flight.lastState>=400;
        if(delayed!=stateDelayed) { stateDelayed=delayed; refresh=true; }
    } else if(!paused) {
        time=std::min(tape.end,time+Ms(double(now-lastTick)*speeds[speedIndex]));
        auto before=cursor;
        auto beforeWep=flight.v[Wep],beforeBoost=flight.v[Boost];
        S previous=flight.model;
        tape.advance(flight,cursor,time,[&](const Event& e) {
            if(e.indicators && previous!=flight.model) { previous=flight.model; enginePage=0; }
        });
        if(time>=tape.end) paused=true;
        refresh=before!=cursor || beforeWep!=flight.v[Wep] || beforeBoost!=flight.v[Boost];
    }
    lastTick=now;
    if(now-lastScan>=250) {updateAnchor(); lastScan=now;}
    const bool parked=mode==Real && flight.state==Status::Hangar;
    if(refresh && !parked) hudDirty=true;
    updateHud();
    if(now-lastPaint>=(parked && page!=Settings?500:100) || (refresh && !parked)) {
        const bool covered=game && GetForegroundWindow()==game && IsWindowVisible(hud);
        if(!IsIconic(main) && !autoTest && (!covered || now-lastPaint>=500))
            InvalidateRect(main,nullptr,FALSE);
        if(!covered || now-lastPaint>=500) lastPaint=now;
    }
    if(autoTest) benchmark();
}
void App::submitPaint() {
    if(pendingSample<0) return;
    latencies.push_back(std::max(0LL,ticks()-pendingSample)); pendingSample=-1;
    if(latencies.size()>2400) latencies.pop_front();
}
void App::paint() {
    PAINTSTRUCT ps{}; HDC dc=BeginPaint(main,&ps);
    try {
        RECT r{}; GetClientRect(main,&r);
        if(r.right>0 && r.bottom>0) {
            windowBuffer.resize(r.right,r.bottom);
            {Canvas c(windowBuffer,scale,false); render(c);}
            BitBlt(dc,0,0,r.right,r.bottom,windowBuffer.dc,0,0,SRCCOPY);
            submitPaint();
        }
    } catch(...) { EndPaint(main,&ps);throw; }
    EndPaint(main,&ps);
}
void App::benchmark() {
    if(pendingSample>=0) {
        windowBuffer.resize(width,height);
        {Canvas c(windowBuffer,1,false); render(c);}
        submitPaint();
    }
    if(ticks()-testStart>=testDuration) {
        std::ofstream out(home/L"validation"/"paint.txt");
        PROCESS_MEMORY_COUNTERS mem{};
        GetProcessMemoryInfo(GetCurrentProcess(),&mem,sizeof(mem));
        FILETIME creation{},exit{},kernel{},user{};
        GetProcessTimes(GetCurrentProcess(),&creation,&exit,&kernel,&user);
        auto seconds=[](FILETIME t){return (double(t.dwHighDateTime)*4294967296.+t.dwLowDateTime)/1.e7;};
        const auto elapsed=ticks()-testStart;
        out<<"elapsed_ms="<<elapsed<<" peak_working_set_bytes="<<mem.PeakWorkingSetSize
           <<" cpu_seconds="<<seconds(kernel)+seconds(user)<<" processors="<<std::thread::hardware_concurrency()<<"\n";
        std::sort(latencies.begin(),latencies.end());
        std::sort(requests.begin(),requests.end());
        out<<"samples="<<latencies.size()<<" requests="<<links[0].count<<" successful="<<requests.size();
        if(!requests.empty()) out<<" http_p95_ms="<<requests[requests.size()*95/100];
        if(!latencies.empty()) out<<" paint_p95_ms="<<latencies[latencies.size()*95/100];
        out<<"\n";
        out<<"hangar="<<(flight.state==Status::Hangar)<<" model_visible="<<!flight.model.empty()
           <<" engine_rows="<<flight.engines.size()<<" map_responses="<<session.mapResponses<<"\n";
        for(int i=0;i<2;i++) {
            const auto& d=links[i];
            out<<endpoints[i].path<<" requests="<<d.count<<" errors="<<d.failures
               <<" fallbacks="<<d.fallbacks<<" gaps="<<d.gaps<<" max_success_gap_ms="<<d.maxGap<<"\n";
        }
        out.close();
        PostMessageW(main,WM_CLOSE,0,0);
    }
}
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR args,int show) {
    using namespace wt;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const bool endurance=wcscmp(args,L"--endurance")==0;
    const bool test=endurance || wcscmp(args,L"--benchmark")==0;
    HANDLE mutex=CreateMutexW(nullptr,FALSE,test?L"Local\\WTviewerCheck":L"Local\\WTviewerApp");
    if(mutex && GetLastError()==ERROR_ALREADY_EXISTS) {
        HWND old=FindWindowW(winClass,title);
        if(old && !test) {ShowWindow(old,SW_RESTORE);SetForegroundWindow(old);}
        CloseHandle(mutex);return 0;
    }
    Gdiplus::GdiplusStartupInput startup; ULONG_PTR token{};
    if(Gdiplus::GdiplusStartup(&token,&startup,nullptr)!=Gdiplus::Ok) return 1;
    int result=0;
    try {
        App a; a.autoTest=test;
        if(endurance) a.testDuration=7200000;
        a.init(instance,show);
        MSG msg{};
        while(GetMessageW(&msg,nullptr,0,0)>0) {TranslateMessage(&msg);DispatchMessageW(&msg);}
    } catch(...) {
        if(!test) MessageBoxW(nullptr,L"无法启动，请检查系统资源和程序目录。",L"WTviewer",MB_ICONERROR);
        result=1;
    }
    Gdiplus::GdiplusShutdown(token);
    if(mutex) CloseHandle(mutex);
    return result;
}
