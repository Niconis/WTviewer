#include "app.hpp"
namespace wt {
namespace {
BOOL CALLBACK findGame(HWND h,LPARAM p) {
    if(!IsWindowVisible(h)) return TRUE;
    wchar_t name[160]{};
    GetWindowTextW(h,name,int(std::size(name)));
    if(wcsncmp(name,L"War Thunder (",13)!=0 && wcscmp(name,L"War Thunder")!=0) return TRUE;
    *reinterpret_cast<HWND*>(p)=h;
    return FALSE;
}
RECT area(HWND target) {
    RECT r{};
    if(target && !IsIconic(target) && GetClientRect(target,&r) && r.right>200 && r.bottom>200) {
        MapWindowPoints(target,nullptr,reinterpret_cast<POINT*>(&r),2);
        return r;
    }
    MONITORINFO mi{};mi.cbSize=sizeof(mi);
    GetMonitorInfoW(MonitorFromWindow(target,MONITOR_DEFAULTTOPRIMARY),&mi);
    return mi.rcWork;
}
}
void App::updateAnchor() {
    if(!IsWindow(game) || !IsWindowVisible(game)) {
        game=nullptr;
        EnumWindows(findGame,reinterpret_cast<LPARAM>(&game));
    }
    auto r=area(game && !IsIconic(game)?game:main);
    if(!game || IsIconic(game)) {
        MONITORINFO mi{};mi.cbSize=sizeof(mi);
        GetMonitorInfoW(MonitorFromWindow(main,MONITOR_DEFAULTTONEAREST),&mi);
        r=mi.rcWork;
    }
    if(!EqualRect(&anchor,&r)) {anchor=r;hudDirty=true;}
}
void App::updateHud() {
    if(!anchor.right && !anchor.left) updateAnchor();
    const HWND foreground=GetForegroundWindow();
    const bool gameFront=game && !IsIconic(game) && foreground==game;
    const bool ourFront=foreground==main;
    const bool visible=prefs.visible && !autoTest && !inDialog &&
        (!locked || (mode==Real ? (gameFront || (ourFront && game && !IsIconic(game))) : ourFront));
    if(!visible) {
        if(IsWindowVisible(hud)) ShowWindow(hud,SW_HIDE);
        if(hudBuffer.dc) {hudBuffer.release();hudDirty=true;}
        return;
    }
    if(!hudDirty && IsWindowVisible(hud)) return;
    const auto msize=drawHud();
    if(!msize.width) return;
    const int x=msize.rect.left,y=msize.rect.top,pw=msize.rect.right-x,ph=msize.rect.bottom-y;
    BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    POINT dest{x,y},src{0,0};
    SIZE dims{pw,ph};
    if(!UpdateLayeredWindow(hud,nullptr,&dest,&dims,hudBuffer.dc,&src,0,&blend,ULW_ALPHA)) {
        report(L"透明窗绘制失败，可使用主窗口仪表");return;
    }
    hudRect=msize.rect;
    if(!IsWindowVisible(hud) || (gameFront && !(GetWindowLongPtrW(hud,GWL_EXSTYLE)&WS_EX_TOPMOST)))
        SetWindowPos(hud,HWND_TOPMOST,x,y,pw,ph,SWP_SHOWWINDOW|SWP_NOACTIVATE);
    hudDirty=false;
    submitPaint();
}
HudSize App::drawHud() {
    const auto& l=layout();
    int size=l.font;
    const bool horizontal=l.horizontal;
    const auto accent=palette[l.color];
    bool valid=flight.state==Status::Flying;
    const bool standaloneRpm=l.has(EngineRpm),standalonePower=l.has(EnginePower);
    std::vector<std::pair<int,int>> items;
    if(valid || !locked) for(int i:l.order) {
        if(motorFor(i)!=MotorCount && !flight.engines.empty()) {
            for(auto& entry:flight.engines) items.emplace_back(i,entry.first);
        } else items.emplace_back(i,0);
    }
    const int rows=int(items.size());
    auto showEngine=[&](const auto& m) {
        return l.engines && (m[Throttle] || m[Oil] || m[Water] ||
                            (!standaloneRpm && m[Rpm]) || (!standalonePower && enginePower(m,flight.v[TAS])));
    };
    int engineRows=0;
    for(auto& entry:flight.engines) if(showEngine(entry.second)) ++engineRows;
    int head=size+12, rowHeight=size+9;
    const auto msize=measureHud(l,anchor,rows,engineRows);
    if(!msize.width) return msize;
    const int w=msize.width,h=msize.height,cols=msize.cols;
    const int colWidth=msize.colWidth,captionSize=msize.caption;
    const float factor=msize.scale;
    const int x=msize.rect.left,y=msize.rect.top,pw=msize.rect.right-x,ph=msize.rect.bottom-y;
    hudBuffer.resize(pw,ph);
    {
        Canvas c(hudBuffer,factor);
        if(l.alpha) {
            c.fill({0,0,w,h},0x08121D,8,l.alpha*255/100);
            c.fill({0,9,3,h-18},accent,1,220);
            if(rows) c.fill({11,head,w-22,1},white,0,46);
        }
        bool fresh=valid && !stateDelayed;
        const bool waiting=flight.state==Status::Hangar;
        c.dot(14,head/2+1,3,fresh?accent:waiting?blue:orange);
        W info=locked?(fresh?model():status()):L"拖动定位 · 右键锁定";
        int modeWidth=std::max(41,captionSize*2+6);
        c.text({23,1,w-34-modeWidth,head},info,captionSize,fresh||waiting?white:orange,0,true);
        c.text({w-11-modeWidth,1,modeWidth,head},modeLabel(),captionSize,accent,2,true);
        for(int j=0;j<rows;j++) {
            auto [i,engine]=items[j];
            W value=flight.value(i,l.imperial,engine);
            W u=flight.fieldUnit(i,l.imperial);
            Ink tint=white;
            if(i==Cooling && flight.cooling.insufficient) tint=orange;
            W code=flight.field(i).code;
            if(i==EnginePower && engine && needsPropulsivePower(flight.engines.at(engine))) code=L"推进功率";
            if(engine && (flight.engines.size()>1 || engine!=1)) code+=L" #"+std::to_wstring(engine);
            const bool paired=i==Cooling && !flight.cooling.linked();
            if(horizontal) {
                int left=8+(j%cols)*colWidth,top=head+4+j/cols*(size*2+15);
                if(paired) {
                    // Share the unit in the caption so both labels and all
                    // three digits still fit in a 12 px horizontal layout.
                    u=L"%";
                    value.erase(std::remove(value.begin(),value.end(),L'%'),value.end());
                }
                c.text({left,top,colWidth-5,size},u.empty()?code:code+L"  "+u,captionSize,accent,1,true);
                c.text({left,top+size,colWidth-5,size+9},value,paired?captionSize:size,tint,1,true,i!=Cooling);
            } else {
                int top=head+4+j*rowHeight;
                int unitW=msize.unitWidth,labelW=msize.labelWidth;
                c.text({12,top,labelW,rowHeight},code,captionSize+1,accent,0,true);
                c.text({labelW+12,top,w-(i==Cooling?0:unitW)-labelW-28,rowHeight},value,paired?captionSize+2:size,tint,2,true,i!=Cooling);
                c.text({w-unitW-10,top,unitW+3,rowHeight},u,captionSize,0xC1CED9,0);
            }
        }
        int top=h-5-engineRows*rowHeight;
        if(engineRows) for(auto& [id,m]:flight.engines) {
            if(!showEngine(m)) continue;
            W data=L"#"+std::to_wstring(id);
            if(m[Throttle]) data+=L"   "+fixed(*m[Throttle])+L"%";
            if(!standaloneRpm && m[Rpm]) data+=L"   "+fixed(*m[Rpm])+L" rpm";
            if(!standalonePower && enginePower(m,flight.v[TAS])) data+=
                (needsPropulsivePower(m)?L"   推进 ":L"   ")+flight.value(EnginePower,l.imperial,id)+L" hp";
            for(int k=Oil;k<=Water;k++) if(m[k])
                data+=W(k==Oil?L"   油 ":L"   水 ")+fixed(l.imperial?*m[k]*1.8+32:*m[k])+(l.imperial?L"°F":L"°C");
            c.text({12,top,w-22,rowHeight},data,captionSize,white,0,true);
            top+=rowHeight;
        }
    }
    return msize;
}
}

