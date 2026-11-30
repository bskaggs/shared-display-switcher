#include "watcher.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>

namespace {
constexpr wchar_t appName[]=L"G9 Display Switcher";
constexpr wchar_t windowClass[]=L"G9DisplaySwitcher.Tray";
constexpr wchar_t instanceName[]=L"Local\\G9DisplaySwitcher.Instance";
constexpr UINT trayMessage=WM_APP+1, statusMessage=WM_APP+2, controlMessage=WM_APP+3, doneMessage=WM_APP+4;
enum Command : UINT { show=1, pause, resume, quit, configure };
HWND window{};
HANDLE wake{};
HICON icon{};
bool iconAdded=false;
UINT explorerRestart{};
std::atomic<UINT> requested{0};
std::atomic<bool> stopping{false}, dirty{true}, paused{false};
std::mutex statusLock, hardwareLock;
std::atomic<bool> configuring{false}, reloadProfile{false};
std::wstring status=L"Starting";
std::thread worker;

std::wstring widen(const char* s) { return std::wstring(s,s+strlen(s)); }
std::wstring getStatus() { std::lock_guard<std::mutex> lock(statusLock); return status; }
void report(const std::wstring& text) {
    {
        std::lock_guard<std::mutex> lock(statusLock);
        if (text==status) return;
        status=text;
    }
    logEvent(text);
    PostMessageW(window,statusMessage,0,0);
}
bool interactiveDesktop() {
    HDESK desktop=OpenInputDesktop(0,FALSE,DESKTOP_READOBJECTS);
    if (!desktop) return false;
    wchar_t name[128]{};
    DWORD n{};
    bool ok=GetUserObjectInformationW(desktop,UOI_NAME,name,sizeof(name),&n) && !_wcsicmp(name,L"Default");
    CloseDesktop(desktop);
    return ok;
}
bool rawSame(const Layout& a,const Layout& b) {
    return a.paths.size()==b.paths.size() && a.modes.size()==b.modes.size() &&
        !memcmp(a.paths.data(),b.paths.data(),a.paths.size()*sizeof(PathInfo)) &&
        !memcmp(a.modes.data(),b.modes.data(),a.modes.size()*sizeof(ModeInfo));
}
// Check both the live layout and Windows' remembered layout. A G9 menu hot-plug
// otherwise restores the extended desktop even though the other PC is still selected.
void persistIfNeeded(const Layout& layout,const Layout& live) {
    if (sameDesktop(live,layout) && sameDesktop(Layout::query(true),layout)) return;
    layout.apply();
    if (!sameDesktop(Layout::query(),layout) || !sameDesktop(Layout::query(true),layout))
        throw std::runtime_error("Waiting for Windows to finish the display change");
}


void restoreHome(const Profile& profile) {
    if (!hasFlag(L"away.flag")) return;
    auto live=Layout::query();
    persistIfNeeded(profile.restoreLayout(live),live);
    setFlag(L"away.flag",false);
}
class Watcher {
    Profile profile=loadProfile();
    MonitorInput input;
    unsigned previous=0, consecutive=0;
    ULONGLONG reappeared=0, failureSince=0;
    bool reconcile=true, layoutCurrent=false, blockAway=false;
    Layout live;
    int shared=-1, keep=-1;
    bool extended=false;

    void refresh() {
        live=Layout::query();
        auto devices=identify(live.paths);
        shared=match(devices,profile.devices.at(profile.shared));
        keep=match(devices,profile.devices.at(profile.keep));
        if (keep<0) throw std::runtime_error("Waiting for the monitor that stays active");
        extended=separate(live,shared,keep);
        bool away=hasFlag(L"away.flag");
        if (extended) {
            input.bindSource(sourceName(live.paths[shared]));
            if (!away) {
                auto home=live.primary(shared);
                if (profile.displayId!=input.nativeId || !rawSame(home,profile.home) ||
                    profile.devices[profile.shared].path!=devices[shared].path ||
                    profile.devices[profile.keep].path!=devices[keep].path) {
                    Profile next=profile;
                    next.shared=shared; next.keep=keep; next.displayId=input.nativeId;
                    next.devices=std::move(devices); next.home=std::move(home);
                    storeProfile(next); profile=std::move(next);
                }
            }
        }
        if (extended && away) { if (!reappeared) reappeared=GetTickCount64(); }
        else reappeared=0;
        layoutCurrent=true;
    }
public:
    void reset() { previous=consecutive=0; layoutCurrent=false; reconcile=true; }
    void userResume() { blockAway=false; failureSince=0; reset(); }
    void restore() { restoreHome(profile); reset(); }
    void step(bool displayChanged) {
        if (!interactiveDesktop()) { reset(); return; }
        if (paused.load()) { restore(); report(L"Paused"); return; }
        if (!profile.configured()) { report(L"Choose Configure displays to get started"); return; }
        if (displayChanged || !layoutCurrent) { refresh(); reconcile=true; }
        unsigned selected=0;
        try { selected=input.read(profile.displayId); failureSince=0; }
        catch (const std::runtime_error&) {
            if (extended) input.boundSource.clear();
            if (!failureSince) failureSince=GetTickCount64();
            // Some Windows DDC/CI handles stop working when their output is disabled.
            // Bring it back so it can be read again; avoid repeating the failing switch.
            if (hasFlag(L"away.flag") && GetTickCount64()-failureSince >= (profile.displayId ? 30000ULL : 10000ULL)) {
                restore(); blockAway=true;
            }
            throw;
        }
        if (!selected || selected>65535) throw std::runtime_error("Waiting for a valid monitor input");
        if (selected!=previous) { previous=selected; consecutive=1; reconcile=true; return; }
        if (consecutive<2) ++consecutive;
        if (!reconcile) return;
        if (selected!=profile.homeInput && profile.otherInput && selected!=profile.otherInput) {
            report(L"Unmapped monitor input"); return;
        }
        refresh();
        if (selected==profile.homeInput) {
            if (hasFlag(L"away.flag")) restore();
            else if (extended) {
                auto p=live.source(live.paths[shared]).position;
                if (p.x || p.y) persistIfNeeded(live.primary(shared),live);
            }
            blockAway=false;
            report(L"This PC selected");
        } else {
            if (blockAway) { report(L"Monitor input unreadable with output off - both screens active"); return; }
            if (extended && reappeared && GetTickCount64()-reappeared<8000) return;
            if (shared>=0 && !extended) throw std::runtime_error("Extend the selected displays in Windows");
            // If Windows has already removed the shared display, keep the live
            // extras and make the designated remaining monitor primary.
            Layout smaller=extended ? live.without(shared,keep) : live.primary(keep);
            smaller.apply(true);
            if (!hasFlag(L"away.flag")) setFlag(L"away.flag",true);
            if (extended) {
                moveWindows(sourceName(live.paths[shared]),sourceName(live.paths[keep]));
                Sleep(180);
            }
            persistIfNeeded(smaller,live);
            report(L"Other input selected - shared display away");
        }
        reconcile=false;
    }
};
void runWatcher() {
    std::unique_ptr<Watcher> watcher;
    unsigned ticks=0;
    while (!stopping.load()) {
        if (configuring.load()) { WaitForSingleObject(wake,1000); continue; }
        std::unique_lock<std::mutex> guard(hardwareLock);
        if (configuring.load()) continue;
        if (reloadProfile.exchange(false)) watcher.reset();
        UINT cmd=requested.exchange(0);
        try {
            if (cmd==pause || cmd==resume) {
                setFlag(L"paused.flag",cmd==pause);
                paused.store(cmd==pause);
                if (watcher) watcher->userResume();
            }
            if (!watcher) watcher=std::make_unique<Watcher>();
            if (cmd==quit) {
                watcher->restore();
            } else {
                bool changed=dirty.exchange(false);
                watcher->step(changed || (++ticks%30==0));
            }
        } catch (const std::exception& ex) {
            if (watcher) watcher->reset();
            report(L"Waiting: "+widen(ex.what()));
        }
        if (cmd==quit) { PostMessageW(window,doneMessage,0,0); return; }
        guard.unlock();
        WaitForSingleObject(wake,1000);
    }
}

NOTIFYICONDATAW trayData() {
    NOTIFYICONDATAW n{}; n.cbSize=sizeof(n); n.hWnd=window; n.uID=1;
    return n;
}
void publishIcon() {
    auto n=trayData();
    n.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP|NIF_SHOWTIP;
    n.uCallbackMessage=trayMessage; n.hIcon=icon;
    auto tip=std::wstring(appName)+L"\n"+getStatus();
    wcsncpy_s(n.szTip,tip.c_str(),_TRUNCATE);
    if (iconAdded && Shell_NotifyIconW(NIM_MODIFY,&n)) return;
    iconAdded=Shell_NotifyIconW(NIM_ADD,&n)!=FALSE;
    if (iconAdded) { n.uVersion=NOTIFYICON_VERSION_4; Shell_NotifyIconW(NIM_SETVERSION,&n); }
    else SetTimer(window,1,2000,nullptr);
}
void menu(POINT at) {
    HMENU popup=CreatePopupMenu();
    if (!popup) return;
    std::wstring title=std::wstring(appName)+L"  |  "+getStatus();
    AppendMenuW(popup,MF_STRING|MF_GRAYED,0,title.c_str());
    AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
    AppendMenuW(popup,MF_STRING,configure,L"&Configure displays...");
    bool isPaused=paused.load();
    AppendMenuW(popup,MF_STRING,isPaused ? resume : pause,isPaused ? L"&Resume automatic switching" : L"&Pause and restore both screens");
    AppendMenuW(popup,MF_STRING,quit,L"E&xit and restore both screens");
    SetForegroundWindow(window);
    UINT cmd=TrackPopupMenu(popup,TPM_RIGHTBUTTON|TPM_RETURNCMD|TPM_NONOTIFY,at.x,at.y,0,window,nullptr);
    DestroyMenu(popup);
    PostMessageW(window,WM_NULL,0,0);
    if (cmd) PostMessageW(window,controlMessage,cmd,0);
}
POINT iconPosition() {
    NOTIFYICONIDENTIFIER id{}; id.cbSize=sizeof(id); id.hWnd=window; id.uID=1;
    RECT r{};
    if (SUCCEEDED(Shell_NotifyIconGetRect(&id,&r))) return {(r.left+r.right)/2,r.top};
    POINT p{}; GetCursorPos(&p); return p;
}
void configureDisplays() {
    if (configuring.exchange(true)) { SetForegroundWindow(GetLastActivePopup(window)); return; }
    try {
        std::unique_lock<std::mutex> guard(hardwareLock);
        Profile p;
        try { p=loadProfile(); } catch (const std::exception& e) { logEvent(widen(e.what())); }
        if (p.configured()) {
            try { restoreHome(p); } catch (const std::exception& e) { logEvent(widen(e.what())); }
        }
        if (showSettings(window,p)) setFlag(L"away.flag",false);
    } catch (const std::exception& e) {
        MessageBoxW(window,widen(e.what()).c_str(),appName,MB_ICONWARNING);
    }
    reloadProfile.store(true); dirty.store(true); configuring.store(false); SetEvent(wake);
}
LRESULT CALLBACK windowProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if (msg==explorerRestart && explorerRestart) { iconAdded=false; publishIcon(); return 0; }
    switch (msg) {
    case trayMessage:
        if (LOWORD(lp)==WM_CONTEXTMENU || LOWORD(lp)==NIN_SELECT || LOWORD(lp)==NIN_KEYSELECT)
            menu(iconPosition());
        return 0;
    case controlMessage:
        if (wp==configure) configureDisplays();
        else if (wp==show) menu(iconPosition());
        else if (wp==pause || wp==resume || wp==quit) { requested.store(static_cast<UINT>(wp)); SetEvent(wake); }
        return 0;
    case statusMessage: publishIcon(); return 0;
    case WM_DISPLAYCHANGE:
    case WM_POWERBROADCAST:
        dirty.store(true); SetEvent(wake); return msg==WM_POWERBROADCAST ? TRUE : 0;
    case WM_TIMER:
        if (iconAdded) KillTimer(hwnd,1); else publishIcon();
        return 0;
    case WM_CLOSE: PostMessageW(hwnd,controlMessage,quit,0); return 0;
    case doneMessage: DestroyWindow(hwnd); return 0;
    case WM_DESTROY: {
        auto n=trayData(); Shell_NotifyIconW(NIM_DELETE,&n);
        stopping.store(true); SetEvent(wake); PostQuitMessage(0); return 0;
    }}
    return DefWindowProcW(hwnd,msg,wp,lp);
}
int diagnostic(bool validate) {
    auto current=Layout::query();
    auto profile=loadProfile();
    if (!profile.configured()) throw std::runtime_error("No configured displays");
    const auto devices=identify(current.paths);
    const auto shared=match(devices,profile.devices[profile.shared]);
    Layout restored=profile.restoreLayout(current);
    if (validate) {
        const auto names=identify(restored.paths);
        restored.apply(true);
        restored.without(match(names,profile.devices[profile.shared]),match(names,profile.devices[profile.keep])).apply(true);
    }
    MonitorInput input;
    if (shared>=0) input.bindSource(sourceName(current.paths[shared]));
    auto selected=input.read(profile.displayId);
    std::string s="Shared input="+std::to_string(selected)+" displays="+std::to_string(current.paths.size())+
      " saved_displays="+std::to_string(Layout::query(true).paths.size())+
      " paused="+std::to_string(hasFlag(L"paused.flag"))+" away="+std::to_string(hasFlag(L"away.flag"))+
      " home_input="+std::to_string(profile.homeInput)+" other_input="+std::to_string(profile.otherInput)+
      " reader="+(profile.displayId ? "NVIDIA" : "Windows-DDC")+
      (validate ? " both_layouts_validated=1" : "")+"\r\n";
    DWORD n{}; WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),s.data(),static_cast<DWORD>(s.size()),&n,nullptr);
    return 0;
}
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR args,int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    try {
        std::wstring arg=args;
        if (arg==L"--status" || arg==L"--check") return diagnostic(arg==L"--check");
        UINT initial=show;
        if (arg==L"--configure") initial=configure;
        else if (arg==L"--pause") initial=pause;
        else if (arg==L"--resume") initial=resume;
        else if (arg==L"--exit") initial=quit;
        else if (!arg.empty() && arg!=L"--background") return 2;
        HANDLE mutex=CreateMutexW(nullptr,FALSE,instanceName);
        if (!mutex) return 3;
        if (GetLastError()==ERROR_ALREADY_EXISTS) {
            HWND existing=nullptr;
            for (int i=0; i<15 && !existing; ++i) {
                existing=FindWindowW(windowClass,nullptr);
                if (!existing) Sleep(100);
            }
            if (existing && arg!=L"--background") PostMessageW(existing,controlMessage,initial,0);
            CloseHandle(mutex); return existing ? 0 : 4;
        }
        if (initial==quit) { CloseHandle(mutex); return 0; }
        wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if (!wake) return 5;
        icon=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(101),IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_DEFAULTCOLOR));
        if (!icon) return 6;
        WNDCLASSW wc{}; wc.lpfnWndProc=windowProc; wc.hInstance=instance;
        wc.lpszClassName=windowClass; wc.hIcon=icon;
        if (!RegisterClassW(&wc)) return 7;
        explorerRestart=RegisterWindowMessageW(L"TaskbarCreated");
        window=CreateWindowExW(WS_EX_TOOLWINDOW,windowClass,appName,WS_POPUP,0,0,0,0,nullptr,nullptr,instance,nullptr);
        if (!window) return 8;
        try { migrateLegacy(); } catch (const std::exception& e) { logEvent(widen(e.what())); }
        paused.store(hasFlag(L"paused.flag"));
        if (initial==pause || initial==resume) requested.store(initial);
        publishIcon();
        logEvent(L"Native tray app started");
        worker=std::thread(runWatcher);
        if (initial==configure || (arg.empty() && !hasFlag(L"profile.bin"))) PostMessageW(window,controlMessage,configure,0);
        else if (arg.empty()) PostMessageW(window,controlMessage,show,0);
        MSG msg{};
        while (GetMessageW(&msg,nullptr,0,0)>0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        stopping.store(true); SetEvent(wake); worker.join();
        CloseHandle(wake); DestroyIcon(icon); CloseHandle(mutex);
        return 0;
    } catch (const std::exception& ex) {
        auto message=widen(ex.what());
        logEvent(message);
        DWORD n{}; WriteFile(GetStdHandle(STD_ERROR_HANDLE),ex.what(),static_cast<DWORD>(strlen(ex.what())),&n,nullptr);
        return 1;
    }
}
