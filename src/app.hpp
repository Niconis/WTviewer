#pragma once
#include "draw.hpp"
#include "timeline.hpp"
#include "live.hpp"
#include "session.hpp"
#include <future>

namespace wt {
constexpr int width=900,height=620;
constexpr Box track{40,401,820,28};
enum Page { Monitor, Design, Review, Settings };
enum class PreferencesPage { Diagnostics, Storage };
enum Mode { Real, Demo, Log };
struct Hit { Box b; std::function<void()> click; };
struct Link {
    Ms ok=-1,request=0,maxGap=0;
    Health health=Health::waiting;
    W error;
    unsigned count=0,failures=0,gaps=0,fallbacks=0;
};
struct App {
    HWND main{},hud{},game{};
    Buffer windowBuffer,hudBuffer;
    float scale=1;
    bool scrubbing=false, locked=true, paused=false, hotkey=true;
    bool configSafe=true,inDialog=false, hudDirty=true, draggingHud=false, stateDelayed=false;
    int mouseX=-1,mouseY=-1;
    POINT origin{};
    RECT anchor{},hudRect{};
    Ms lastTick=0,lastPaint=0,lastScan=0,noticeUntil=0;
    Ms pendingSample=-1,recordStart=0;
    std::deque<Ms> latencies;
    std::array<Link,2> links{};
    std::vector<Hit> hits;
    fs::path home,config,recordPath,source;
    W notice;
    Profiles prefs;
    Page page=Monitor;
    PreferencesPage section=PreferencesPage::Diagnostics;
    LogList inventory;
    bool confirmClear=false;
    Mode mode=Real;
    Flight flight;
    S manualModel, detectedModel;
    Ms detectedAt=-1, manualAt=-1;
    void chooseModel();
    void setModel(S id,Ms now);
    void publishModel(const S& id,Ms now);
    std::vector<S> searchModels(const W& query) const;
    Live live;
    Session session;
    Recorder recorder;
    Timeline tape;
    // Lives until the loader future has joined.
    std::atomic_bool closing{false};
    std::future<Timeline> loading;
    ~App() { closing=true; live.stop(); }
    fs::path opening;
    std::deque<Point> recent;
    size_t cursor=0;
    Ms time=0,from=0,to=0;
    int speedIndex=1,exampleId=0,enginePage=0;
    bool chart[4]={true,true,false,false};
    bool autoTest=false;
    S editingLimits;
    Ms testStart=0,testDuration=15000;
    std::vector<Ms> requests;
    Layout& layout() {return prefs.get(flight.model);}
    W model() const {
        if(flight.state==Status::Hangar) return L"车库";
        if(flight.model=="me-262c-2b") return L"Me 262 C-2b";
        if(flight.model=="me-262c") return L"Me 262 C";
        return flight.model.empty()?L"未知机型":wide(flight.model);
    }
    W status() const;
    W modeLabel() const {return mode==Real?L"实时":mode==Demo?L"样例":L"回放";}
    void init(HINSTANCE instance,int show);
    void tick();
    void setMode(Mode m,Timeline data={});
    void replay(Ms at);
    void sample(int index);
    void selectLog();
    void openSettings(PreferencesPage section);
    void clearLogs();
    void exportCsv();
    void recording();
    void savePrevious();
    void syncSession();
    void save();
    void changed();
    void toggleEdit();
    void toggleHud();
    void updateAnchor();
    HudSize drawHud();
    void updateHud();
    void report(W msg,Ms hold=4200);
    void process(const Event& e);
    bool expireLive(Ms now);
    void accept(const Event& e);
    void submitPaint();
    void button(Canvas& c,Box box,const W& label,std::function<void()> click,bool selected=false,Ink ink=white,int size=14);
    void action(Box b,std::function<void()> fn) {hits.push_back({b,std::move(fn)});}
    void render(Canvas& c);
    void overview(Canvas& c);
    void estimates(Canvas& c,bool imperial);
    void designer(Canvas& c);
    void review(Canvas& c);
    void settings(Canvas& c);
    void diagnostics(Canvas& c);
    void graph(Canvas& c,Box b,bool history);
    void scrub(int x);
    fs::path dialog(bool save,const wchar_t* label,const wchar_t* ext,W name={},const fs::path& folder={});
    void importLayout(bool write);
    void reposition(UINT dpi, RECT* suggested=nullptr);
    void paint();
    void benchmark();
};
inline constexpr double speeds[]={.5,1,2,4};
inline constexpr const wchar_t* examples[]={L"正常飞行",L"机库等待",L"字段缺失",L"断线恢复",L"机型切换"};
}
