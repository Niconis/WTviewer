#include "codec.hpp"
#include "app.hpp"
#include <iostream>

using namespace wt;
static int tests=0;
#define TEST(x) do{ if(!(x)) throw std::runtime_error("failed line " + std::to_string(__LINE__)+": " #x); ++tests; }while(false)

static BYTE alpha(const Buffer& buffer,int x,int y) {
    if(x<0 || y<0 || x>=buffer.width || y>=buffer.height) throw std::runtime_error("HUD probe outside bitmap");
    return static_cast<const BYTE*>(buffer.pixels)[4*(y*buffer.width+x)+3];
}
static void savePreview(Buffer& buffer,const fs::path& path) {
    const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
    Gdiplus::Bitmap bmp(buffer.width,buffer.height,4*buffer.width,
                        PixelFormat32bppPARGB,static_cast<BYTE*>(buffer.pixels));
    if(bmp.Save(path.c_str(),&png)!=Gdiplus::Ok) throw std::runtime_error("PNG export failed");
}
static void checkManualModel() {
    App a; a.autoTest=true;
    TEST(a.searchModels(L"Me 262_C-2B")==std::vector<S>{"me-262c-2b"});
    TEST(a.searchModels(L"p-51h-5_na").at(0)=="p-51h-5_na");
    TEST(a.searchModels(L"109G6").at(0)=="bf-109g-6");
    TEST(a.searchModels(L"unlisted").empty());
    a.prefs.models["unlisted_test"]={};
    TEST(a.searchModels(L"Unlisted").at(0)=="unlisted_test");
    auto file=fs::temp_directory_path()/("wt-manual-"+stamp()+".jsonl");
    a.recorder.start(file,0,Layout{});
    a.setModel("p-51h-5_na",0);
    auto state=[&](Ms t) {
        a.process(decode(t,false,{{"valid",true},{"IAS, km/h",450},{"throttle 1, %",110}}));
    };
    state(10);
    a.process(decode(20,true,{{"valid",false}}));
    a.process(decode(50,true,{{"valid",true}}));
    TEST(a.flight.model==a.manualModel && a.flight.v[Wep]);
    for(int t=100;t<=3000;t+=100) state(t);
    TEST(a.links[1].count==2 && a.flight.model=="p-51h-5_na");
    a.process(decode(3010,true,{{"valid",true},{"type","bf-109g-6"}}));
    TEST(a.flight.model=="p-51h-5_na");
    a.setModel("",3020);
    TEST(a.flight.model=="bf-109g-6");
    state(3030);
    a.recorder.stop(3040);
    Timeline tape; tape.read(file); fs::remove(file);
    Flight replay; size_t cursor=0;
    tape.seek(replay,cursor,2950); TEST(replay.model=="p-51h-5_na");
    tape.advance(replay,cursor,3030); TEST(replay.model=="bf-109g-6");
    a.setModel("custom_jet",3100);
    a.setModel("",4200);
    TEST(a.flight.model.empty());
    a.setModel("custom_jet",4300);
    a.sample(0);
    auto before=a.flight.model;
    state(4900);
    TEST(a.flight.model==before);
    a.process(mapStatus(5000,{{"valid",false}}));
    a.process(mapStatus(5500,{{"valid",false}}));
    TEST(a.session.hangar && a.manualModel.empty());
    a.setMode(Real);
    TEST(a.flight.state==Status::Hangar && a.flight.model.empty());
}
static void checkConnection() {
    App a; a.autoTest=true;
    auto file=fs::temp_directory_path()/("wt-retry-"+stamp()+".jsonl");
    a.recorder.start(file,0,Layout{});
    auto state=[&](Ms t) {
        a.process(decode(t,false,{{"valid",true},{"RPM 1",3001},{"power 1, hp",2262.4},
            {"throttle 1, %",110},{"H, m",2000},{"TAS, km/h",360},{"Mfuel, kg",140-t/1000.}}));
    };
    auto type=[&](Ms t) { a.process(decode(t,true,{{"valid",true},{"type","p-51h-5_na"}})); };
    auto fail=[&](Ms t,bool indicator,Health health,DWORD error=0) {
        Event e; e.t=t; e.indicators=indicator; e.health=health; e.error=error; e.status=503;
        a.process(e);
    };
    for(int i=0;i<=200;i++) { type(i*100); state(i*100); }
    const auto prev=a.recent.size();
    fail(20100,false,Health::unavailable,ERROR_WINHTTP_TIMEOUT);
    fail(20150,true,Health::malformed);
    fail(20200,false,Health::malformed);
    fail(20400,false,Health::unavailable);
    TEST(!a.expireLive(20999) && a.flight.state==Status::Flying);
    TEST(a.flight.v[Rate] && a.flight.v[Range] && a.flight.v[Wep] && a.flight.model=="p-51h-5_na");
    TEST(a.recent.size()==prev && a.flight.lastState==20000 && a.links[0].failures==3);
    TEST(a.flight.value(EnginePower,false)==L"2262.4" && a.flight.value(EngineRpm,false)==L"3001");
    type(20999); state(20999);
    TEST(a.flight.v[Rate]==0 && a.flight.v[Range] && a.flight.value(Wep,false)==L"08:12");
    TEST(a.links[0].gaps==0 && a.links[1].gaps==0 && a.links[0].maxGap==999);
    // The indicator connection can time out without clearing live RPM or hp.
    state(21400); state(21800);
    TEST(a.expireLive(21999) && a.flight.model.empty() && a.flight.state==Status::Flying);
    TEST(a.links[1].gaps==1 && a.flight.value(EnginePower,true)==L"2262.4");
    type(22100); TEST(a.flight.v[Wep] && a.flight.v[Range]);
    // Only a confirmed state timeout cuts the series and clears stale values.
    fail(22200,false,Health::unavailable,ERROR_WINHTTP_TIMEOUT);
    auto requests=a.links[0].count;
    TEST(!a.expireLive(22799) && a.expireLive(22800));
    TEST(a.flight.state==Status::Lost && !a.flight.v[Rate] && !a.flight.v[Range] && a.flight.engines.empty());
    TEST(a.links[0].count==requests && a.links[0].gaps==1 && !a.expireLive(22810));
    type(22900); state(23000);
    TEST(a.flight.state==Status::Flying && a.flight.v[Wep] && !a.flight.v[Rate]);
    // Even if the UI was busy, the event timestamps must preserve an outage.
    state(24100);
    TEST(a.links[0].gaps==2 && a.flight.state==Status::Flying && a.recent.back().cut);
    a.process(decode(24101,false,{{"valid",false}}));
    TEST(a.flight.state==Status::Waiting && a.flight.engines.empty());
    a.recorder.stop(24200);
    Timeline tape; tape.read(file); fs::remove(file);
    Flight replay; size_t cursor=0;
    tape.seek(replay,cursor,20800); TEST(replay.v[Range] && replay.state==Status::Flying);
    tape.advance(replay,cursor,22800); TEST(replay.state==Status::Lost);
    tape.advance(replay,cursor,23000); TEST(replay.value(EnginePower,false)==L"2262.4");
    TEST(std::count_if(tape.events.begin(),tape.events.end(),[](auto& e){
        return !e.indicators && e.health==Health::unavailable;
    })==2);
    TEST(retryDelayMs(0)==50 && retryDelayMs(1)==100 && retryDelayMs(5)==1000 && retryDelayMs(99)==1000);
    TEST(fallbackMs+retryDelayMs(0)+retryDelayMs(1)+endpoints[0].intervalMs<staleMs);
    using namespace std::chrono;
    PollSchedule schedule;
    auto t=Clock::now();
    auto first=schedule.begin(t);
    TEST(schedule.inFlight() && schedule.due==t+milliseconds(fallbackMs));
    auto second=schedule.begin(schedule.due);
    TEST(schedule.finish(second,true,t+450ms,t+365ms) && !schedule.inFlight());
    TEST(!schedule.finish(first,false,t+100ms,t+1400ms) && schedule.due==t+450ms);
    auto third=schedule.begin(schedule.due);
    TEST(schedule.finish(third,false,t+550ms,t+460ms) && schedule.due==t+510ms);
    auto fourth=schedule.begin(schedule.due);
    TEST(schedule.finish(fourth,true,t+610ms,t+530ms) && schedule.failures==0);
}
static void check(const fs::path& previews) {
    App a;
    a.autoTest=true; // no writes to profiles.json, no live polling
    a.anchor={0,0,1920,1080};
    a.sample(0); a.replay(35000);
    a.page=Design;
    auto& l=a.layout();
    auto paint=[&] {
        a.windowBuffer.resize(width,height);
        Canvas canvas(a.windowBuffer,1,false);
        a.render(canvas);
    };
    auto click=[&](int x,int y) {
        paint();
        for(auto it=a.hits.rbegin();it!=a.hits.rend();++it) if(it->b.has(x,y)) {
            auto action=it->click; action(); return;
        }
        throw std::runtime_error("Missing control");
    };
    click(270,160);
    TEST(l.order==std::vector<int>({Load,Fuel,Wep,Boost}) && !l.engines);
    click(341,161);
    TEST(l.order==std::vector<int>(std::begin(displayFields),std::end(displayFields)) && l.engines);
    auto rowY=[](int n) {return 194+n*23;};
    click(100,rowY(10));
    TEST(l.has(EngineRpm) && !l.has(EnginePower));
    click(100,rowY(14)); click(339,rowY(14));
    TEST(l.order[13]==EnginePower && l.order.back()==ThrustWeight);
    click(100,rowY(8));
    TEST(l.has(Wep) && !l.has(Boost));
    click(341,161);
    click(100,rowY(7));
    TEST(!l.has(Wep) && l.has(Boost));
    click(341,161);
    click(100,rowY(9));
    TEST(!l.has(EngineRpm) && l.has(EnginePower));
    for(int field:{Boost,PropEfficiency,Cooling,Flaps,ThrustWeight}) {
        click(341,161);
        int index=int(std::find(l.order.begin(),l.order.end(),field)-l.order.begin());
        click(100,rowY(index)); TEST(!l.has(field));
        click(100,rowY(14)); TEST(l.order.back()==field);
        click(339,rowY(14)); TEST(l.order[13]==field);
    }
    click(341,161); click(800,293);
    TEST(!l.engines && l.has(EngineRpm) && l.has(EnginePower));
    TEST(a.flight.value(PropEfficiency,false)==L"80" && a.flight.value(Flaps,true)==L"0");
    TEST(a.flight.cooling.linked() && a.flight.v[Cooling]);
    l.alpha=20;
    a.drawHud();
    TEST(alpha(a.hudBuffer,8,42)==51);
    for(int i=0;i<5;++i) click(740,250);
    TEST(l.alpha==0);
    auto size=a.drawHud();
    TEST(alpha(a.hudBuffer,8,42)==0 && alpha(a.hudBuffer,1,42)==0);
    for(int j=0;j<int(l.order.size());++j) {
        bool label=false,value=false;
        const int top=l.font+16+j*(l.font+9);
        for(int y=int(top*size.scale);y<int((top+l.font+9)*size.scale);++y)
        for(int x=0;x<a.hudBuffer.width;++x) {
            if(alpha(a.hudBuffer,x,y)==0) continue;
            if(x<(size.labelWidth+12)*size.scale) label=true;
            else if(x<(size.width-size.unitWidth-10)*size.scale) value=true;
        }
        TEST(label && value);
    }
    if(!previews.empty()) {
        fs::create_directories(previews);
        savePreview(a.hudBuffer,previews/"transparent.png");
        paint(); savePreview(a.windowBuffer,previews/"settings.png");
        a.page=Monitor;
        paint(); savePreview(a.windowBuffer,previews/"overview.png");
        auto saved=a.flight;
        a.flight.push(decode(36000,true,{{"valid",true},{"type","bf-109g-2"}}));
        a.flight.push(decode(36100,false,{{"valid",true},{"IAS, km/h",497},{"H, m",2100},
            {"flaps, %",15},{"throttle 1, %",100},{"RPM 1",2600},{"power 1, hp",1352.1},
            {"oil temp 1, C",86},{"water temp 1, C",96},{"radiator 1, %",15},{"efficiency 1, %",86}}));
        paint(); savePreview(a.windowBuffer,previews/"split.png");
        a.flight.v[Cooling]=a.flight.v[OilCooling]=100;
        l.alpha=78;
        a.drawHud(); savePreview(a.hudBuffer,previews/"split-vertical.png");
        l.horizontal=true; l.x=.5; l.y=.03;
        l.order={Cooling,Range,PropEfficiency};
        for(int px:{12,20,32}) {
            l.font=px; a.drawHud();
            savePreview(a.hudBuffer,previews/("split-"+std::to_string(px)+".png"));
        }
        l=Layout{}; l.full(); l.engines=false; l.alpha=0;
        a.flight=saved;
        a.openSettings(PreferencesPage::Diagnostics);
        paint(); savePreview(a.windowBuffer,previews/"diagnostics.png");
        a.page=Design;
    }
    click(835,250);
    TEST(l.alpha==5);
    l.alpha=100; click(835,250); TEST(l.alpha==100);
    l.full(); l.horizontal=true; l.x=.51; l.y=.03; l.alpha=78;
    a.drawHud();
    if(!previews.empty()) savePreview(a.hudBuffer,previews/"horizontal.png");
    a.flight.engines[2]={90,2480,80,90,1288.2};
    for(bool horizontal:{true,false}) for(int sizePx:{12,18,32}) {
        l.horizontal=horizontal; l.font=sizePx; l.imperial=true;
        l.engines=false; l.x=l.y=-1;
        auto actual=a.drawHud();
        auto expected=measureHud(l,a.anchor,int(l.order.size())+3,0);
        TEST(EqualRect(&actual.rect,&expected.rect));
        if(!previews.empty() && sizePx==12)
            savePreview(a.hudBuffer,previews/(horizontal?"small-h.png":"small-v.png"));
    }
    click(779,163);
    TEST(l.order==Layout{}.order && !l.engines);
    a.mode=Real; a.page=Monitor;
    auto targets=a.flight.cooling.limits();
    TEST(validLimits(targets));
    if(!previews.empty()) {paint();savePreview(a.windowBuffer,previews/"live-controls.png");}
    click(828,450); TEST(a.editingLimits==a.flight.model);
    if(!previews.empty()) {paint();savePreview(a.windowBuffer,previews/"calibration.png");}
    click(710,345); click(830,388); click(780,445);
    TEST(a.editingLimits.empty() && a.prefs.white.at(a.flight.model)[0]==targets[0]-1);
    TEST(a.flight.cooling.limits()[1]==targets[1]+1);
    a.process(decode(35010,true,{{"valid",true},{"type","p-51h-5_na"}}));
    TEST(a.flight.cooling.limits()[0]==targets[0]-1);
    click(828,450); click(610,440);
    TEST(a.prefs.white.empty() && a.flight.cooling.limits()==targets);
    a.process(decode(35020,true,{{"valid",true},{"type","bf-109g-2"}}));
    TEST(a.editingLimits.empty() && !a.flight.cooling.linked());
    auto root=fs::temp_directory_path()/("wt-journal-"+stamp());
    a.session.init(root);
    auto map=[&](Ms t,bool valid){a.process(mapStatus(t,{{"valid",valid}}));};
    auto hangar=[&](Ms t) {
        a.process(decode(t,true,{{"valid",true},{"type","bf-109g-10"}}));
        a.process(decode(t,false,{{"valid",true},{"Mfuel0, kg",296},{"Mfuel, kg",0},
            {"TAS, km/h",0},{"IAS, km/h",0},{"RPM 1",0},{"throttle 1, %",0},{"power 1, hp",0}}));
    };
    auto state=[&](Ms t) {a.process(decode(t,false,{{"valid",true},{"IAS, km/h",440},
        {"TAS, km/h",460},{"H, m",500},{"Mfuel, kg",150},{"flaps, %",17},
        {"RPM 1",2800},{"power 1, hp",2001.5},{"throttle 1, %",110}}));};
    map(36000,false); hangar(36100);
    TEST(a.status()==L"未进入游戏" && a.flight.model.empty() && !a.flight.cooling.profile);
    TEST(a.flight.engines.empty() && a.recent.empty() && !a.session.recording());
    TEST(!a.session.ready && !fs::exists(root));
    click(270,92); TEST(a.page==Review); click(390,92); TEST(a.page==Settings && a.section==PreferencesPage::Diagnostics);
    click(60,92); TEST(a.page==Monitor);
    map(37000,true); state(37050);
    a.process(decode(37100,true,{{"valid",true},{"type","p-51h-5_na"}}));
    TEST(a.session.recording() && !a.session.ready && a.flight.state==Status::Flying);
    TEST(a.flight.model=="p-51h-5_na");
    // Continue the actual flight while viewing a tape, never record the demo.
    a.sample(4); a.replay(16000);
    TEST(a.flight.model=="sample-twin" && a.session.recording());
    for(int i=1;i<=150;i++) {
        Ms now=37100+100*i;
        if(i%5==0) map(now,true);
        a.process(decode(now,true,{{"valid",true},{"type","p-51h-5_na"}}));
        state(now);
    }
    TEST(a.flight.model=="sample-twin" && !a.session.ready);
    map(52200,false); hangar(52300);
    TEST(a.session.ready && !a.session.recording());
    a.setMode(Real); a.noticeUntil=0;
    TEST(a.status()==L"未进入游戏" && a.flight.model.empty() && a.page==Monitor);
    if(!previews.empty()) {
        paint();savePreview(a.windowBuffer,previews/"hangar.png");
        a.drawHud();savePreview(a.hudBuffer,previews/"hangar-hud.png");
    }
    click(755,95);
    TEST(!a.session.ready && fs::exists(root/"logs"));
    auto path=fs::directory_iterator(root/"logs")->path();
    Timeline result; result.read(path); Flight final; size_t position=0;
    result.seek(final,position,result.end);
    TEST(!result.bad && !result.truncated && final.model=="p-51h-5_na");
    TEST(final.v[Flaps]==17 && final.engines.at(1)[Hp]==2001.5);
    TEST(std::all_of(result.types.begin(),result.types.end(),[](const auto& e){
        return e.model=="p-51h-5_na";
    }));
    TEST(result.events.size()<160);
    a.home=fs::path(L"WTviewer");
    TEST(a.session.logDirectory()==root/"logs");
    a.noticeUntil=0;
    map(54000,true); state(54100); state(54200); map(54300,false); hangar(54400);
    TEST(a.session.ready);
    a.noticeUntil=0;
    auto dir=root/"logs";
    fs::copy_file(path,dir/"my replay.JSONL");
    std::ofstream(dir/"notes.jsonl")<<"{}\n";
    std::ofstream(dir/"notes.txt")<<"keep";
    std::ofstream(root/"profiles.json")<<"keep";
    fs::create_directory(dir/"nested");
    fs::copy_file(path,dir/"nested"/path.filename());
    fs::create_directory(root/"recordings");
    fs::copy_file(path,root/"recordings"/path.filename());
    click(390,92); click(202,150);
    TEST(a.page==Settings && a.section==PreferencesPage::Storage);
    TEST(a.inventory.files.size()==3 && a.inventory.temporary==1 && a.inventory.bytes>0);
    if(!previews.empty()) {paint();savePreview(a.windowBuffer,previews/"storage.png");}
    click(770,496);
    TEST(a.confirmClear && fs::exists(path));
    if(!previews.empty()) {paint();savePreview(a.windowBuffer,previews/"confirm.png");}
    click(770,496); TEST(!a.confirmClear && fs::exists(path));
    click(770,496);
    fs::copy_file(path,dir/"late.jsonl");
    click(610,496);
    TEST(a.inventory.files.size()==4 && fs::exists(path) && !a.confirmClear);
    a.setMode(Log,std::move(result)); a.source=path;
    click(390,92); click(770,496); click(610,496);
    TEST(!fs::exists(path) && !fs::exists(dir/"my replay.JSONL") && !fs::exists(dir/"late.jsonl"));
    TEST(a.mode==Real && a.tape.events.empty() && !a.session.ready && !fs::exists(root/"cache"/"previous.jsonl"));
    TEST(a.inventory.files.empty() && !a.confirmClear && fs::exists(dir/"notes.txt") && fs::exists(dir/"notes.jsonl"));
    TEST(fs::exists(root/"profiles.json") && fs::exists(dir/"nested"/path.filename()));
    TEST(fs::exists(root/"recordings"/path.filename()));
    click(73,151); TEST(a.section==PreferencesPage::Diagnostics);
    fs::remove_all(root);
}
int main(int argc,char** argv) {
    Gdiplus::GdiplusStartupInput input; ULONG_PTR token{};
    if(Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok) return 1;
    int result=0;
    try {
        checkManualModel();
        checkConnection();
        check(argc>1?fs::path(argv[1]):fs::path{});
        std::cout<<tests<<" UI checks passed\n";
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n';result=1; }
    Gdiplus::GdiplusShutdown(token);
    return result;
}
