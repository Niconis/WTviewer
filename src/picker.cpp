#include "app.hpp"
#include "picker.h"

namespace wt {
namespace {
W searchKey(W s) {
    s.erase(std::remove_if(s.begin(),s.end(),[](wchar_t c){
        return c==L' ' || c==L'-' || c==L'_';
    }),s.end());
    for(auto& c:s) if(c>=L'A' && c<=L'Z') c+=L'a'-L'A';
    return s;
}
struct Picker {
    App& app;
    std::vector<S> matches;
    S result;
    bool filling=false;
    W query(HWND h) {
        wchar_t text[129]{};
        GetDlgItemTextW(h,IDC_QUERY,text,129);
        return text;
    }
    void refresh(HWND h) {
        matches=app.searchModels(query(h));
        HWND list=GetDlgItem(h,IDC_MATCHES);
        SendMessageW(list,WM_SETREDRAW,FALSE,0);
        SendMessageW(list,LB_RESETCONTENT,0,0);
        for(const auto& id:matches)
            SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(wide(id).c_str()));
        SendMessageW(list,LB_SETTOPINDEX,0,0);
        SendMessageW(list,WM_SETREDRAW,TRUE,0);
        InvalidateRect(list,nullptr,TRUE);
        EnableWindow(GetDlgItem(h,IDOK),!matches.empty());
    }
};
INT_PTR CALLBACK modelDialog(HWND h,UINT msg,WPARAM w,LPARAM l) {
    try {
        if(msg==WM_INITDIALOG) {
            SetWindowLongPtrW(h,DWLP_USER,l);
            auto& p=*reinterpret_cast<Picker*>(l);
            SendDlgItemMessageW(h,IDC_QUERY,EM_SETLIMITTEXT,128,0);
            SetDlgItemTextW(h,IDC_QUERY,wide(p.app.manualModel).c_str());
            p.refresh(h);
            return TRUE;
        }
        if(msg!=WM_COMMAND) return FALSE;
        auto& p=*reinterpret_cast<Picker*>(GetWindowLongPtrW(h,DWLP_USER));
        const int id=LOWORD(w),code=HIWORD(w);
        if(id==IDC_QUERY && code==EN_CHANGE && !p.filling) p.refresh(h);
        else if(id==IDCANCEL || id==IDC_AUTOMATIC) EndDialog(h,id);
        else if(id==IDC_CUSTOM) {
            W input=p.query(h);
            if(input.empty() || input.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-")!=W::npos ||
               searchKey(input).find_first_not_of(L".")==W::npos) {
                MessageBoxW(h,L"请输入完整游戏标识，仅可包含英文字母、数字、点、短横线和下划线。",L"机型标识",MB_OK);
                return TRUE;
            }
            p.result.clear();
            for(auto c:input) p.result.push_back(static_cast<char>(c));
            EndDialog(h,IDOK);
        } else if(id==IDOK || (id==IDC_MATCHES && (code==LBN_SELCHANGE || code==LBN_DBLCLK))) {
            auto index=SendDlgItemMessageW(h,IDC_MATCHES,LB_GETCURSEL,0,0);
            if(p.matches.empty()) return TRUE;
            if(index==LB_ERR) index=0;
            p.result=p.matches.at(size_t(index));
            p.filling=true;
            SetDlgItemTextW(h,IDC_QUERY,wide(p.result).c_str());
            p.filling=false;
            if(id==IDOK || code==LBN_DBLCLK) EndDialog(h,IDOK);
        } else return FALSE;
        return TRUE;
    } catch(...) { EndDialog(h,-1); return TRUE; }
}
}
std::vector<S> App::searchModels(const W& query) const {
    static const auto builtIn=[] {
        auto ids=thermalModels();
        for(auto& id:massModels()) ids.push_back(std::move(id));
        for(auto& id:powerModels()) ids.push_back(std::move(id));
        return ids;
    }();
    auto ids=builtIn;
    for(const auto& item:prefs.models) ids.push_back(item.first);
    for(const auto& item:prefs.white) ids.push_back(item.first);
    if(!detectedModel.empty()) ids.push_back(detectedModel);
    if(!manualModel.empty()) ids.push_back(manualModel);
    std::sort(ids.begin(),ids.end());
    ids.erase(std::unique(ids.begin(),ids.end()),ids.end());
    const W key=searchKey(query);
    std::vector<S> exact,prefix,other;
    for(const auto& id:ids) {
        const W label=wide(id);
        W name=searchKey(label);
        auto pos=name.find(key);
        if(pos==W::npos) continue;
        if(label==query) exact.insert(exact.begin(),id);
        else if(name==key) exact.push_back(id);
        else if(!pos) prefix.push_back(id);
        else other.push_back(id);
    }
    exact.insert(exact.end(),prefix.begin(),prefix.end());
    exact.insert(exact.end(),other.begin(),other.end());
    return exact;
}
void App::chooseModel() {
    Picker picker{*this,{},{}};
    inDialog=true;
    auto result=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_MODEL),main,
                                modelDialog,reinterpret_cast<LPARAM>(&picker));
    inDialog=false;
    if(result==-1) report(L"无法打开机型选择窗口");
    else if(result==IDOK || result==IDC_AUTOMATIC) {
        if(mode!=Real || session.hangar) {report(L"请在实时飞行时选择机型");return;}
        setModel(result==IDOK?picker.result:S{},ticks());
        report(manualModel.empty()?L"已恢复自动检测":L"手动机型  "+wide(manualModel));
    }
}
}
