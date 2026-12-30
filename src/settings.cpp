#include "app.hpp"
namespace wt {
void App::openSettings(PreferencesPage which) {
    page=Settings; section=which; confirmClear=false;
    if(which==PreferencesPage::Storage) inventory=session.listLogs();
}
void App::clearLogs() {
    if(loading.valid()) {report(L"日志读取中，请稍后再试");return;}
    if(!confirmClear) {
        inventory=session.listLogs();
        confirmClear=!inventory.files.empty();
        return;
    }
    const auto result=session.clearLogs(inventory);
    if(mode==Log && !source.empty() && std::find(inventory.files.begin(),inventory.files.end(),source)!=inventory.files.end()) {
        std::error_code ec;
        if(!fs::exists(source,ec) && !ec) {setMode(Real);source.clear();}
    }
    openSettings(PreferencesPage::Storage);
    if(result.changed) report(L"日志列表已变化，请核对后重新清除");
    else if(result.failed) report(L"已清除 "+std::to_wstring(result.removed)+L" 个文件，"+std::to_wstring(result.failed)+L" 个文件无法删除");
    else report(L"已清除 "+std::to_wstring(result.removed)+L" 个飞行日志文件");
}
void App::settings(Canvas& c) {
    const bool data=section==PreferencesPage::Storage;
    button(c,{25,138,120,34},L"连接诊断",[this]{openSettings(PreferencesPage::Diagnostics);},!data);
    button(c,{154,138,120,34},L"数据管理",[this]{openSettings(PreferencesPage::Storage);},data);
    if(!data) {diagnostics(c);return;}
    button(c,{793,138,82,34},L"刷新",[this]{openSettings(PreferencesPage::Storage);},false,gray);
    c.fill({25,188,850,166},panel,10);
    c.text({47,199,310,31},L"本地飞行日志",17,white,0,true);
    c.text({374,199,476,31},(home/L"logs").wstring(),13,gray,2);
    c.fill({48,240,802,1},line);
    const wchar_t* labels[]={L"暂存日志",L"已保存日志",L"可清除空间"};
    double bytes=double(inventory.bytes);
    W values[]={std::to_wstring(inventory.temporary)+L" 份",std::to_wstring(inventory.files.size()-inventory.temporary)+L" 份",
        bytes>=1048576?fixed(bytes/1048576,2)+L" MB":bytes>=1024?fixed(bytes/1024,1)+L" KB":fixed(bytes)+L" B"};
    for(int i=0;i<3;i++) {
        int x=48+i*274;
        c.text({x,253,243,24},labels[i],14,gray);
        c.text({x,279,243,49},values[i],25,i==2?mint:white,0,true);
    }
    c.fill({25,368,850,168},panel,10);
    c.text({47,381,600,30},confirmClear?L"确认永久删除这些飞行日志？":L"清除缓存",17,confirmClear?red:white,0,true);
    c.text({47,416,793,28},L"将删除暂存日志和 logs 文件夹中的飞行日志。此操作无法撤销。",14,gray);
    c.text({47,443,788,26},L"保留正在记录的本局、手动录制目录 recordings、个人配置和其他文件。",13,gray);
    if(inventory.incomplete) c.text({47,478,495,34},L"有无法访问的文件或链接，已跳过。",13,orange);
    if(confirmClear) {
        button(c,{563,480,137,34},L"确认清除",[this]{clearLogs();},false,red);
        button(c,{714,480,137,34},L"取消",[this]{confirmClear=false;});
    } else if(!inventory.files.empty())
        button(c,{714,480,137,34},L"清除缓存",[this]{clearLogs();},false,red);
    else c.text({712,480,139,34},L"暂无可清除日志",14,quiet,2);
}
void App::designer(Canvas& c) {
    auto& l=layout();
    c.fill({25,140,387,396},panel,10);
    c.text({42,149,132,32},L"显示字段",16,white,0,true);
    button(c,{243,149,71,30},L"精简",[this]{layout().order={Load,Fuel,Wep,Boost};layout().engines=false;changed();});
    button(c,{321,149,72,30},L"完整",[this]{layout().full();changed();});
    auto order=l.order;
    for(int i:displayFields) if(!l.has(i)) order.push_back(i);
    for(int n=0;n<int(order.size());n++) {
        int i=order[n],y=182+n*23;bool on=l.has(i);
        Box b{34,y,267,23};
        if(b.has(mouseX,mouseY)) c.fill(b,sub,4);
        c.fill({44,y+6,15,15},on?mint:line,4);
        if(on) {c.path(47,y+13,51,y+17,bg,2);c.path(51,y+17,56,y+10,bg,2);}
        c.text({70,y,123,26},flight.field(i).label,14,on?white:gray);
        W suffix=(i==Range || i==Wep || i==Boost)?L"分:秒":flight.fieldUnit(i,l.imperial);
        if((i>=Energy && i<=Wep) || i==Boost) suffix=L"估算  "+suffix;
        if(i==ThrustWeight) suffix=L"估算  "+suffix;
        if(i==Cooling) suffix=flight.cooling.linked()?L"油水联动 %":L"主散热 · 滑油 %";
        c.text({192,y,103,26},suffix,12,quiet,2);
        action(b,[this,i,on] {
            auto& v=layout().order;
            if(on && v.size()==1) {report(L"至少保留一个字段");return;}
            auto found=std::find(v.begin(),v.end(),i);
            if(on && found!=v.end()) v.erase(found);
            if(!on && found==v.end()) v.push_back(i);
            changed();
        });
        if(on && n>0) button(c,{321,y+1,31,21},L"↑",[this,n]{
            auto& v=layout().order;if(n<int(v.size())) std::swap(v[n],v[n-1]);changed();});
        if(on && n+1<int(l.order.size())) button(c,{361,y+1,31,21},L"↓",[this,n]{
            auto& v=layout().order;if(n+1<int(v.size()))std::swap(v[n],v[n+1]);changed();});
    }
    c.fill({428,140,447,260},panel,10);
    c.text({448,149,186,32},L"外观与单位",16,white,0,true);
    button(c,{732,150,124,29},L"恢复默认布局",[this]{
        layout()=Layout{};changed();
    },false,gray,13);
    auto label=[&](int x,int y,W s){c.text({x,y,87,32},s,14,gray);};
    label(448,191,L"排列");
    button(c,{513,191,61,31},L"竖排",[this]{layout().horizontal=false;changed();},!l.horizontal);
    button(c,{579,191,61,31},L"横排",[this]{layout().horizontal=true;changed();},l.horizontal);
    label(662,191,L"单位");
    button(c,{725,191,62,31},L"公制",[this]{layout().imperial=false;changed();},!l.imperial);
    button(c,{793,191,63,31},L"英制",[this]{layout().imperial=true;changed();},l.imperial);
    label(448,235,L"字号");label(662,235,L"底色浓度");
    for(int j=0;j<2;j++) {
        int x=j?725:513;
        for(int sign:{-1,1}) button(c,{x+(sign>0?96:0),235,31,31},sign>0?L"+":L"−",[this,j,sign]{
            auto& cfg=layout();
            if(!j) cfg.font=std::clamp(cfg.font+sign,12,32);
            else cfg.alpha=std::clamp(cfg.alpha+sign*5,0,100);
            changed();
        });
        c.text({x+31,235,65,31},j?std::to_wstring(l.alpha)+L"%":std::to_wstring(l.font),15,white,1,true,true);
    }
    label(448,279,L"强调色");
    for(int k=0;k<5;k++) {
        int x=529+k*37;
        c.dot(x,295,12,l.color==k?white:sub);c.dot(x,295,10,bg);c.dot(x,295,8,palette[k]);
        action({x-15,280,30,30},[this,k]{layout().color=k;changed();});
    }
    button(c,{715,279,141,31},l.engines?L"折叠发动机组":L"显示发动机组",[this]{layout().engines=!layout().engines;changed();},l.engines);
    if(l.alpha) c.fill({447,324,409,57},0x08121D,6,l.alpha*255/100);
    c.text({458,325,88,55},flight.field(l.order[0]).code,14,palette[l.color],0,true);
    c.text({546,325,l.order[0]==Cooling?196:145,55},flight.value(l.order[0],l.imperial),l.order[0]==Cooling?std::min(l.font,19):l.font,white,1,true,l.order[0]!=Cooling);
    c.text({693,325,65,55},flight.fieldUnit(l.order[0],l.imperial),13,gray);
    c.text({750,325,92,55},L"首项预览",12,quiet,2);
    c.fill({428,413,447,123},panel,10);
    c.text({448,424,237,31},model(),15,white,0,true);
    button(c,{687,424,79,29},L"导入",[this]{importLayout(false);},false,gray,13);
    button(c,{776,424,80,29},L"导出",[this]{importLayout(true);},false,gray,13);
    bool bound=prefs.bound(flight.model);
    button(c,{447,472,194,38},bound?L"取消机型绑定":L"另存为当前机型",[this]{
        if(flight.model.empty()) {report(L"当前没有有效机型");return;}
        if(prefs.bound(flight.model)) prefs.models.erase(flight.model);
        else prefs.models[flight.model]=prefs.common;
        changed();report(prefs.bound(flight.model)?L"已绑定，以后的改动仅用于此机型":L"已恢复使用通用配置");
    },bound);
    button(c,{652,472,204,38},L"复制通用配置到此机型",[this]{
        if(flight.model.empty()){report(L"当前没有有效机型");return;}
        prefs.models[flight.model]=prefs.common;changed();report(L"已复制并绑定通用配置");
    });
}
}
