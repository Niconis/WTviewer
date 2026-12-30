#include "app.hpp"
#include <shellapi.h>

namespace wt {
namespace {
constexpr int chartIds[]={IAS,Alt,Load,Fuel};
constexpr Ink chartInk[]={mint,blue,orange,0xC8A8FF};
W engineText(const std::array<Num, MotorCount>& m,Num tas,bool us) {
    W out;
    if(m[Throttle]) out+=L"油门  "+fixed(*m[Throttle])+L"%     ";
    if(m[Rpm]) out+=L"转速  "+fixed(*m[Rpm])+L" rpm     ";
    if(auto hp=enginePower(m,tas)) out+=(needsPropulsivePower(m)?L"推进功率  ":L"功率  ")+fixed(*hp,*hp==0?0:1)+L" hp     ";
    if(m[Thrust]) out+=L"推力  "+fixed(*m[Thrust])+L" kgf     ";
    if(m[Efficiency]) out+=L"桨效  "+fixed(*m[Efficiency])+L"%     ";
    for(int i=Oil;i<=Water;i++) if(m[i])
        out+=W(i==Oil?L"油温  ":L"水温  ")+fixed(us?*m[i]*1.8+32:*m[i])+(us?L" °F    ":L" °C    ");
    return out;
}
W prettyTime(Ms t) {return duration(t)+L"."+std::to_wstring(t%1000/100);}
}
void App::button(Canvas& c,Box b,const W& s,std::function<void()> fn,bool chosen,Ink ink,int size) {
    bool hover=b.has(mouseX,mouseY);
    c.fill(b,chosen?(hover?0x335B5D:0x203E43):(hover?0x34465B:sub),6);
    c.text(b,s,size,chosen?mint:ink,1,chosen);
    action(b,std::move(fn));
}
void App::render(Canvas& c) {
    hits.clear();
    c.mark(26,22);
    c.text({76,12,144,42},L"WTviewer",25,white,0,true,true);
    c.fill({225,18,1,31},line);
    c.dot(248,34,4,flight.state==Status::Flying?mint:flight.state==Status::Hangar?blue:orange);
    c.text({263,9,198,25},status(),14,white,0,true);
    const bool selectable=mode==Real && flight.state!=Status::Hangar;
    c.text({263,33,selectable?120:184,21},model(),13,gray);
    if(selectable) button(c,{385,31,65,24},manualModel.empty()?L"选机型":L"手动",
                          [this]{chooseModel();},!manualModel.empty(),white,13);
    button(c,{459,17,78,34},L"实时",[this]{if(mode!=Real)setMode(Real);else page=Monitor;},mode==Real);
    button(c,{543,17,94,34},L"播放样例",[this]{sample(exampleId);},mode==Demo);
    button(c,{643,17,98,34},L"打开日志",[this]{selectLog();},mode==Log);
    if(mode==Real && flight.state==Status::Hangar) {
        c.text({753,17,122,34},L"等待进入对局",14,gray,1);
    } else if(mode==Real) {
        Box b{753,17,122,34};
        c.fill(b,b.has(mouseX,mouseY)?0x683F48:0x412C36,6);
        c.dot(771,34,4,red);
        c.text({783,17,85,34},recorder.on()?L"停止 "+duration(ticks()-recordStart):L"开始录制",14,red,1,true);
        action(b,[this]{recording();});
    } else {
        button(c,{753,17,122,34},paused?L"继续播放":L"暂停播放",[this]{
            if(time==tape.end) replay(0);
            paused=!paused;
        },!paused);
    }
    c.fill({0,68,width,1},line);
    constexpr const wchar_t* tabs[]={L"飞行仪表",L"悬浮布局",L"飞行复盘",L"设置"};
    for(int i=0;i<4;i++) {
        Box b{18+i*112,70,96,52};
        c.text(b,tabs[i],15,i==page?mint:b.has(mouseX,mouseY)?white:gray,1,i==page);
        if(i==page) c.fill({b.x+15,119,66,3},mint,1);
        action(b,[this,i]{confirmClear=false;if(i==Settings) openSettings(section);else page=Page(i);});
    }
    if(page==Monitor) {
        const Box saveLog{676,79,199,34};
        W summary=session.ready?L"已暂存上一段":L"暂无上一段日志";
        if(session.ready && session.durationMs>0) summary+=L"  "+duration(session.durationMs);
        if(!session.ready && session.recording()) summary=L"本局飞行记录中";
        c.text({463,72,199,46},summary,13,session.ready?mint:gray,2);
        if(session.ready) button(c,saveLog,L"保存上一段飞行日志",[this]{savePrevious();},true);
        else {
            c.fill(saveLog,sub,6);
            c.text(saveLog,L"保存上一段飞行日志",14,quiet,1);
        }
    } else c.text({596,72,276,46},prefs.bound(flight.model)?L"机型配置  /  "+model():L"通用配置",13,gray,2);
    c.fill({0,122,width,1},line);
    switch(page) {
        case Monitor:overview(c); break;
        case Design:designer(c); break;
        case Review:review(c); break;
        case Settings:settings(c); break;
    }
    c.fill({0,551,width,1},line);
    c.text({26,566,90,34},L"悬浮仪表",15,white,0,true);
    button(c,{119,567,89,34},prefs.visible?L"已开启":L"已隐藏",[this]{toggleHud();},prefs.visible);
    button(c,{217,567,110,34},locked?L"解锁拖动":L"锁定穿透",[this]{toggleEdit();},!locked);
    button(c,{336,567,94,34},L"重置位置",[this]{layout().x=layout().y=-1;save();report(L"已重置到游戏左侧中部");});
    c.text({445,567,130,34},prefs.bound(flight.model)?L"机型配置":L"通用配置",13,gray,1);
    c.text({540,562,332,24},!locked?L"拖动悬浮窗，右键锁定":hotkey?L"Ctrl + Alt + H   显示 / 隐藏":L"快捷键已占用",13,gray,2);
    W hint=locked?L"已锁定 · 鼠标穿透":L"编辑时可接收鼠标";
    if(mode==Real && locked && prefs.visible && (!game || IsIconic(game))) hint+=L" · 等待游戏窗口";
    c.text({540,584,332,22},hint,12,quiet,2);
    if(ticks()<noticeUntil) {
        c.fill({170,506,560,40},0x30575B,8);
        c.text({180,506,540,40},notice,14,white,1,true);
    }
}
void App::overview(Canvas& c) {
    if(flight.state==Status::Hangar) {
        c.fill({25,144,850,390},panel,10);
        c.fill({405,212,90,90},0x203E43,45);
        c.mark(432,245);
        c.text({60,313,780,52},L"未进入游戏",29,white,1,true);
        c.text({60,367,780,34},L"进入试飞或对局后，飞行仪表和日志记录会自动开始。",15,gray,1);
        c.text({60,425,780,30},session.ready?L"上一段日志已暂存，下局结束前可点击右上方按钮保存。":L"飞行结束后，可以在这里保存上一段飞行日志。",14,session.ready?mint:gray,1);
        return;
    }
    auto& l=layout();
    for(int i=0;i<5;i++) {
        int x=25+i*172;
        c.fill({x,144,162,108},panel,10);
        c.text({x+15,155,100,24},spec[i].label,14,gray);
        c.text({x+85,155,62,24},spec[i].code,12,i==0?mint:quiet,2,true,true);
        c.text({x+14,178,142,43},flight.value(i,l.imperial),31,white,0,true,true);
        c.text({x+16,218,135,22},unit(i,l.imperial),13,gray);
    }
    c.fill({25,264,518,101},panel,10);
    c.text({43,267,130,26},L"表速趋势",15,white,0,true);
    c.text({185,267,138,26},L"襟翼   "+flight.value(Flaps,false)+(flight.v[Flaps]?L"%":L""),13,mint,1);
    c.text({324,267,199,26},W(L"最近 60 秒   /   ")+unit(IAS,l.imperial),13,gray,2);
    graph(c,{46,297,475,37},false);
    c.fill({25,375,518,98},panel,10);
    c.text({43,380,120,27},L"机型性能",16,white,0,true);
    if(const auto* stats=wikiPerformance(flight.model)) {
        c.text({164,380,252,27},L"历史模式 · 满改    /    G 限值按满油",12,gray,2);
        button(c,{427,382,98,24},L"战雷 Wiki  ↗",[this,stats] {
            W url=L"https://wiki.warthunder.com/unit/"+wide(stats->id);
            if(INT_PTR(ShellExecuteW(main,L"open",url.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)
                report(L"无法打开战雷 Wiki");
        },false,mint,12);
        constexpr int x[]={43,148,244,344,425,529};
        constexpr const wchar_t* labels[]={L"最大速度",L"对应海拔",L"最大高度",L"回转时间",L"极限 G 值"};
        auto values=stats->readings(l.imperial);
        for(int i=0;i<5;++i) {
            int w=x[i+1]-x[i]-4;
            c.text({x[i],410,w,21},labels[i],13,gray);
            c.text({x[i],432,w,29},values[i],15,mint,0,true,true);
        }
    } else {
        c.text({43,411,480,42},flight.model.empty()?L"等待读取机型":L"战雷 Wiki 暂无该机型的性能数据",14,gray);
    }
    estimates(c,l.imperial);
    c.fill({25,485,850,49},panel,8);
    if(flight.engines.empty()) {
        c.text({43,485,810,49},flight.state==Status::Flying?L"当前数据未包含发动机读数":L"正在等待飞行数据，可点击「播放样例」预览仪表。",14,gray);
    } else {
        int n=int(flight.engines.size());enginePage=std::clamp(enginePage,0,n-1);
        auto it=std::next(flight.engines.begin(),enginePage);
        c.text({43,485,94,49},L"发动机 "+std::to_wstring(it->first),15,white,0,true);
        c.text({140,485,n>1?606:716,49},engineText(it->second,flight.v[TAS],l.imperial),14,gray);
        if(n>1) button(c,{754,494,106,31},L"下一台  ›",[this,n]{enginePage=(enginePage+1)%n;});
    }
}
void App::estimates(Canvas& c,bool imperial) {
    auto& guide=flight.cooling;
    c.fill({559,264,316,209},panel,10);
    const bool canEdit=mode==Real && validLimits(guide.limits());
    if(canEdit && editingLimits==flight.model) {
        c.text({578,271,220,28},L"校准最高白温",16,white,0,true);
        c.text({578,300,280,24},L"填入变黄前的最高整度，仅用于当前机型",13,gray);
        auto apply=[this,id=flight.model](WhiteLimits limits) {
            if(mode!=Real || flight.model!=id) return;
            if(validLimits(limits)) prefs.white[id]=limits;
            else prefs.white.erase(id);
            flight.cooling.calibrated=limits;
            flight.cooling.update(flight.lastState,flight.v,flight.engines);
            hudDirty=true; save();
        };
        const auto targets=guide.limits();
        for(int i:{0,1}) {
            int y=331+i*41;
            c.text({578,y,112,32},i?L"滑油温度":L"水温 / 缸温",14,white);
            c.text({735,y,78,32},fixed(targets[i])+L" °C",16,mint,1,true);
            for(int sign:{-1,1}) button(c,{sign>0?820:695,y,34,32},sign>0?L"+":L"−",
                [apply,i,sign,targets] {
                    auto next=targets;
                    next[i]+=sign;
                    if(validLimits(next)) apply(next);
                });
        }
        button(c,{578,424,136,32},L"恢复机型估算",[apply]{apply({});},false,gray,13);
        button(c,{725,424,129,32},L"完成",[this]{editingLimits.clear();},true);
        return;
    }
    c.text({578,270,170,26},L"飞行估算",16,white,0,true);
    int y=295;
    for(int i:{Energy,Rate,Range,Wep,Boost,ThrustWeight}) {
        c.text({578,y,103,18},flight.field(i).label,14,gray);
        c.text({681,y,117,18},flight.value(i,imperial),17,mint,2,true,true);
        c.text({805,y,65,18},flight.fieldUnit(i,imperial),12,gray);
        y+=18;
    }
    c.fill({578,407,276,1},line);
    c.text({578,411,76,30},L"推荐散热",14,gray);
    auto percent=[](Num n)->W {return n?fixed(*n)+L"%":L"—";};
    W recommended=guide.linked()?L"油水联动  "+percent(flight.v[Cooling]):
        L"主散热 "+percent(flight.v[Cooling])+L"    滑油 "+percent(flight.v[OilCooling]);
    if(!flight.v[Cooling] && !flight.v[OilCooling]) recommended=L"—";
    c.text({654,411,201,30},recommended,16,guide.insufficient?orange:mint,2,true);
    W hint=guide.target(imperial);
    if(hint.empty()) hint=L"暂无可用的机型散热数据";
    if(guide.insufficient) hint=L"满开仍可能过热 · 请降低功率";
    c.text({578,441,canEdit?211:283,24},hint,13,guide.insufficient?orange:gray);
    if(canEdit) button(c,{795,440,60,25},L"校准",[this]{editingLimits=flight.model;},false,mint,13);
}
void App::graph(Canvas& c,Box b,bool history) {
    Ms right=history?tape.end:mode==Real?ticks():time;
    Ms left=history?0:right-60000;
    if(right<=left) right=left+1;
    const auto pos=[&](Ms t){return b.x+int(double(t-left)/double(right-left)*b.w);};
    for(int i=0;i<5;i++) c.path(b.x,b.y+i*b.h/4,b.x+b.w,b.y+i*b.h/4,line);
    for(int i=0;i<=4;i++) {
        int x=b.x+i*b.w/4;
        W s=history?duration(right*i/4):i==4?L"当前":L"−"+std::to_wstring(60-i*15)+L" s";
        c.text({x-(i==4?70:i==0?0:35),b.y+b.h+6,70,21},s,12,quiet,i==4?2:i==0?0:1);
    }
    auto plot=[&](const auto& data) {
        bool any=false;
        auto it=std::lower_bound(data.begin(),data.end(),left,[](auto& p,Ms t){return p.t<t;});
        if(it!=data.begin()) --it;
        auto end=std::upper_bound(it,data.end(),right,[](Ms t,auto& p){return t<p.t;});
        Ms gap=-1;
        for(auto p=it;p!=end;++p) {
            if(!p->valid && gap<0) gap=std::max(left,p->t);
            if(p->valid && gap>=0) { c.fill({pos(gap),b.y,std::max(2,pos(p->t)-pos(gap)),b.h},red,0,30);gap=-1; }
        }
        if(gap>=0) c.fill({pos(gap),b.y,std::max(2,b.x+b.w-pos(gap)),b.h},red,0,30);
        for(int j=0;j<(history?4:1);j++) {
            if(history && !chart[j]) continue;
            int i=chartIds[j]; double lo=1.e12,hi=-1.e12;
            for(auto p=it;p!=end;++p) if(p->v[i]) {
                lo=std::min(lo,*p->v[i]);hi=std::max(hi,*p->v[i]);
            }
            if(lo>hi) continue;
            any=true;
            int x0=-1,y0=0;
            const auto ink=chartInk[j];
            for(auto p=it;p!=end;++p) {
                if(!p->valid || !p->v[i] || p->cut) x0=-1;
                if(!p->valid || !p->v[i]) continue;
                int x=std::max(b.x,pos(p->t)),y=b.y+b.h-5-int((hi==lo?.5:(*p->v[i]-lo)/(hi-lo))*(b.h-10));
                if(x0>=0 && x!=x0) c.path(x0,y0,x,y,ink,1.8f);
                if(x0<0) c.dot(x,y,2,ink);
                x0=x;y0=y;
            }
            if(x0>=0) { c.path(x0,y0,b.x+b.w,y0,ink,1.5f);c.dot(b.x+b.w,y0,3,ink); }
            if(!history) {
                double factor=layout().imperial?spec[IAS].factor:1;
                c.text({b.x+4,b.y,66,19},fixed(hi*factor),12,gray);
                c.text({b.x+4,b.y+b.h-20,66,19},fixed(lo*factor),12,gray);
            }
        }
        if(!any) c.text(b,L"暂无可绘制的数据",14,gray,1);
    };
    if(mode==Real) plot(recent);else plot(tape.points);
    if(history) {
        if(from>0) c.fill({b.x,b.y,pos(from)-b.x,b.h},bg,0,180);
        if(to<right) c.fill({pos(to),b.y,pos(right)-pos(to),b.h},bg,0,180);
        c.path(pos(time),b.y,pos(time),b.y+b.h,white,1.5f);
    }
}
void App::review(Canvas& c) {
    if(mode==Real) {
        c.fill({25,142,850,393},panel,10);
        c.text({51,170,760,40},L"回看一次飞行",23,white,0,true);
        c.text({51,219,760,31},L"打开飞行日志，拖动时间轴查看读数，选择区间导出 CSV。",15,gray);
        button(c,{51,270,145,38},L"打开日志",[this]{selectLog();},true);
        if(!recordPath.empty() && !recorder.on()) button(c,{211,270,165,38},L"上次录制",[this]{
            auto p=recordPath; opening=p;
            if(!loading.valid()) loading=std::async(std::launch::async,[p]{Timeline s; s.read(p); return s;});
        });
        c.fill({51,350,794,1},line);
        c.text({51,372,725,31},L"离线样例",16,white,0,true);
        for(int i=0;i<5;i++) button(c,{51+160*i,420,145,39},examples[i],[this,i]{sample(i);});
        c.text({51,475,788,31},L"切换来源会停止手动录制。回放期间仍会自动暂存游戏中的飞行。",13,quiet);
        return;
    }
    c.fill({25,140,850,301},panel,10);
    if(mode==Demo) {
        for(int i=0;i<5;i++) button(c,{40+i*116,152,108,32},examples[i],[this,i]{sample(i);},i==exampleId);
    } else c.text({40,150,570,35},source.filename().wstring(),15,white,0,true);
    c.text({634,150,220,35},prettyTime(time)+L"   /   "+prettyTime(tape.end),16,mint,2,true,true);
    for(int j=0;j<4;j++) {
        int i=chartIds[j],x=40+206*j;
        Box b{x,197,197,34};
        c.fill(b,b.has(mouseX,mouseY)?line:sub,6);
        c.dot(x+14,214,4,chart[j]?chartInk[j]:quiet);
        c.text({x+27,197,168,34},W(spec[i].label)+L"   "+flight.value(i,layout().imperial)+L" "+unit(i,layout().imperial),
            13,chart[j]?white:quiet,0,chart[j]);
        action(b,[this,j]{chart[j]=!chart[j];});
    }
    graph(c,{40,247,820,119},true);
    int x=track.x+(tape.end?int(double(time)/double(tape.end)*track.w):0);
    c.fill({track.x,413,track.w,4},line,2);
    if(x>track.x) c.fill({track.x,413,x-track.x,4},mint,2);
    c.dot(x,415,6,mint);
    action(track,[]{});
    button(c,{25,455,93,34},L"重新播放",[this]{replay(0);paused=false;});
    button(c,{126,455,80,34},fixed(speeds[speedIndex],speedIndex==0?1:0)+L" ×",[this]{speedIndex=(speedIndex+1)%4;});
    button(c,{222,455,108,34},L"设为起点",[this]{from=time;to=std::max(to,time);});
    button(c,{338,455,108,34},L"设为终点",[this]{to=time;from=std::min(from,time);});
    button(c,{454,455,88,34},L"全段",[this]{from=0;to=tape.end;});
    c.text({548,455,202,34},prettyTime(from)+L"  –  "+prettyTime(to),14,white,1);
    button(c,{755,455,120,34},L"导出 CSV",[this]{exportCsv();},true);
    c.text({27,501,850,34},L"点击指标切换曲线，各项独立缩放。红色区间表示中断。导出使用当前布局字段与公制单位。",13,gray);
}
void App::diagnostics(Canvas& c) {
    c.fill({25,188,850,196},panel,10);
    c.text({45,195,423,33},L"WTviewer   /   127.0.0.1:8111",17,white,0,true,true);
    c.text({485,195,366,33},mode==Real?L"自机模式   ·   100 ms 轮询":L"回放中，后台继续暂存真实飞行",14,mint,2);
    int positions[]={46,197,320,454,567,674};
    const wchar_t* head[]={L"端点",L"状态",L"最近成功",L"请求耗时",L"响应次数",L"最近错误"};
    for(int i=0;i<6;i++) c.text({positions[i],233,115,27},head[i],13,quiet);
    for(int j=0;j<2;j++) {
        auto& d=links[j];
        int y=261+j*36;
        c.fill({45,y,808,1},line);
        W t=d.ok<0?L"—":fixed(double(ticks()-d.ok)/1000,1)+L" 秒前";
        W state=d.health==Health::online?L"正常":d.health==Health::inactive?L"无效帧":
            d.health==Health::waiting?L"等待":d.ok>=0 && ticks()-d.ok<staleMs?L"重试中":L"异常";
        W labels[]={j?L"/indicators":L"/state",state,t,d.count?std::to_wstring(d.request)+L" ms":L"—",
            std::to_wstring(d.count),d.error.empty()?L"—":d.error};
        for(int i=0;i<6;i++) c.text({positions[i],y,i==5?184:positions[i+1]-positions[i]-5,36},labels[i],14,
            i==1?(d.health==Health::online?mint:orange):white);
    }
    W missing;
    for(int i=0;i<Energy;i++) if(!flight.v[i]) {if(!missing.empty()) missing+=L"、";missing+=spec[i].label;}
    if(flight.model.empty()) missing+=missing.empty()?L"机型":L"、机型";
    c.text({46,338,809,34},flight.state==Status::Hangar?L"未进入游戏，车库预览读数已隐藏":L"缺失字段    "+(missing.empty()?W(L"无"):missing),14,gray);
    c.fill({25,401,850,135},panel,10);
    W p95=L"—";
    if(!latencies.empty()) {
        auto v=latencies;std::sort(v.begin(),v.end());
        p95=std::to_wstring(v[v.size()*95/100])+L" ms";
    }
    c.text({45,411,808,33},W(L"响应至绘制 P95    ")+p95+L"       ·       "+std::to_wstring(latencies.size())+
        L" 个样本       ·       "+(game?L"已找到游戏窗口":L"未找到游戏窗口"),14,white,0,true);
    for(int i=0;i<2;i++) {
        const auto& d=links[i];
        W summary=(i?W(L"仪表"):W(L"状态"))+L"    请求失败 "+std::to_wstring(d.failures)+
            L" 次    慢请求补发 "+std::to_wstring(d.fallbacks)+L" 次    中断 "+std::to_wstring(d.gaps)+
            L" 次    最长响应间隔 "+std::to_wstring(d.maxGap)+L" ms";
        c.text({45,446+26*i,805,26},summary,13,gray);
    }
    c.text({45,500,805,26},L"无数据时请先进入试飞，检查自定义难度中的「允许使用网页界面」。",13,quiet);
}
}
