#include "watcher.h"
#include "settings_ids.h"
#include <cwctype>
namespace {
std::wstring codeText(unsigned code) {
    if (!code) return L"Any";
    wchar_t text[12]{}; swprintf_s(text,L"0x%02X",code); return text;
}
unsigned codeValue(HWND dlg,int item,bool allowAny) {
    wchar_t buf[96]{}; GetDlgItemTextW(dlg,item,buf,96);
    std::wstring text=buf;
    auto first=text.find_first_not_of(L" \t");
    if (first!=std::wstring::npos) text=text.substr(first,text.find_last_not_of(L" \t")-first+1);
    else text.clear();
    if (allowAny && (text.empty() || !_wcsicmp(text.c_str(),L"Any"))) return 0;
    wchar_t* end=nullptr;
    unsigned long n=wcstoul(text.c_str(),&end,text.size()>2 && !_wcsnicmp(text.c_str(),L"0x",2) ? 16:10);
    if (!n || n>65535 || !end || *end) throw std::runtime_error("Learn an input or enter a code such as 0x11.");
    return n;
}
struct Dialog {
    Profile& profile;
    std::vector<Monitor> choices;
    MonitorInput reader;
    int learnedFor=-1;
    int selected(HWND dlg,int id) {
        auto index=SendDlgItemMessageW(dlg,id,CB_GETCURSEL,0,0);
        if (index==CB_ERR) throw std::runtime_error("Choose both monitors.");
        return static_cast<int>(index);
    }
    void open(HWND dlg) {
        auto layout=Layout::query();
        choices=identify(layout.paths);
        for (size_t i=0;i<choices.size();++i) {
            auto source=sourceName(layout.paths[i]); auto slash=source.find_last_of(L'\\');
            auto label=choices[i].name+L"  ("+source.substr(slash==source.npos ? 0:slash+1);
            if (!choices[i].serial.empty()) label+=L", "+choices[i].serial.substr(choices[i].serial.find(L'-')+1);
            label+=L")";
            for (int id:{IDC_SHARED,IDC_KEEP}) SendDlgItemMessageW(dlg,id,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
        }
        if (profile.configured()) {
            SendDlgItemMessageW(dlg,IDC_SHARED,CB_SETCURSEL,match(choices,profile.devices[profile.shared]),0);
            SendDlgItemMessageW(dlg,IDC_KEEP,CB_SETCURSEL,match(choices,profile.devices[profile.keep]),0);
            SetDlgItemTextW(dlg,IDC_HOME,codeText(profile.homeInput).c_str());
            SetDlgItemTextW(dlg,IDC_OTHER,codeText(profile.otherInput).c_str());
        } else SetDlgItemTextW(dlg,IDC_OTHER,L"Any");
        SetDlgItemTextW(dlg,IDC_NOTE,choices.size()<2 ? L"Connect both monitors and extend the Windows desktop, then reopen this dialog." :
            L"Automatic switching pauses while this dialog is open.");
    }
    void learn(HWND dlg,bool other) {
        int chosen=selected(dlg,IDC_SHARED);
        auto live=Layout::query();
        auto active=identify(live.paths);
        int pos=match(active,choices[chosen]);
        if (pos>=0) reader.bindSource(sourceName(live.paths[pos]));
        else if (learnedFor!=chosen) throw std::runtime_error("Wait for the shared display to reconnect, then try Learn again.");
        learnedFor=chosen;
        unsigned code=reader.read(reader.nativeId);
        Sleep(250);
        if (code!=reader.read(reader.nativeId) || !code || code>65535)
            throw std::runtime_error("The input is changing. Try Learn again in a moment.");
        SetDlgItemTextW(dlg,other ? IDC_OTHER:IDC_HOME,codeText(code).c_str());
        SetDlgItemTextW(dlg,IDC_NOTE,L"Input read from the selected monitor. Choose Save to use these settings.");
    }
    void save(HWND dlg) {
        auto shared=selected(dlg,IDC_SHARED),keep=selected(dlg,IDC_KEEP);
        if (shared==keep) throw std::runtime_error("Choose a different monitor to stay active.");
        Profile next;
        next.homeInput=codeValue(dlg,IDC_HOME,false); next.otherInput=codeValue(dlg,IDC_OTHER,true);
        if (next.homeInput==next.otherInput) throw std::runtime_error("The two input assignments must differ.");
        auto live=Layout::query(); next.devices=identify(live.paths);
        int s=match(next.devices,choices[shared]), k=match(next.devices,choices[keep]);
        if (!separate(live,s,k)) throw std::runtime_error("Extend the Windows desktop across both selected monitors before saving.");
        next.shared=s; next.keep=k; next.home=live.primary(s);
        reader.bindSource(sourceName(live.paths[s]));
        next.displayId=reader.nativeId;
        next.home.apply(true); next.home.without(s,k).apply(true);
        storeProfile(next); profile=std::move(next);
    }
};
INT_PTR CALLBACK procedure(HWND dlg,UINT msg,WPARAM wp,LPARAM lp) {
    auto* state=reinterpret_cast<Dialog*>(GetWindowLongPtrW(dlg,DWLP_USER));
    try {
        if (msg==WM_INITDIALOG) {
            state=reinterpret_cast<Dialog*>(lp);
            SetWindowLongPtrW(dlg,DWLP_USER,lp);
            state->open(dlg); return TRUE;
        }
        if (msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(wp)==IDCANCEL)) { EndDialog(dlg,IDCANCEL); return TRUE; }
        if (msg!=WM_COMMAND || !state) return FALSE;
        switch (LOWORD(wp)) {
        case IDC_SHARED:
            if (HIWORD(wp)==CBN_SELCHANGE) {
                SetDlgItemTextW(dlg,IDC_HOME,L""); SetDlgItemTextW(dlg,IDC_OTHER,L"Any");
                SetDlgItemTextW(dlg,IDC_NOTE,L"Learn this PC's input for the newly selected display.");
            }
            return TRUE;
        case IDC_LEARN_HOME: case IDC_LEARN_OTHER: state->learn(dlg,LOWORD(wp)==IDC_LEARN_OTHER); return TRUE;
        case IDOK: state->save(dlg); EndDialog(dlg,IDOK); return TRUE;
        }
    } catch (const std::exception& ex) {
        std::string m=ex.what(); SetDlgItemTextW(dlg,IDC_NOTE,std::wstring(m.begin(),m.end()).c_str()); return TRUE;
    }
    return FALSE;
}
}
bool showSettings(HWND owner,Profile& profile) {
    Dialog state{profile,{},{}};
    auto rc=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_SETTINGS),owner,procedure,reinterpret_cast<LPARAM>(&state));
    if (rc==-1) winCheck(GetLastError(),"Opening display settings");
    return rc==IDOK;
}
