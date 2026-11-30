#include "watcher.h"

namespace {
struct Destination {
    std::wstring from, to;
    HMONITOR source{};
    MONITORINFOEXW a{}, b{};
};
BOOL CALLBACK getMonitor(HMONITOR handle,HDC, LPRECT, LPARAM param) {
    auto& dest = *reinterpret_cast<Destination*>(param);
    MONITORINFOEXW m{}; m.cbSize = sizeof(m);
    if (GetMonitorInfoW(handle,&m)) {
        if (dest.from == m.szDevice) { dest.source=handle; dest.a=m; }
        if (dest.to == m.szDevice) dest.b=m;
    }
    return TRUE;
}
RECT fit(RECT window, RECT from, RECT to) {
    LONG width = std::clamp(window.right-window.left,1L,to.right-to.left);
    LONG height = std::clamp(window.bottom-window.top,1L,to.bottom-to.top);
    LONG x=std::clamp(to.left+window.left-from.left,to.left,to.right-width);
    LONG y=std::clamp(to.top+window.top-from.top,to.top,to.bottom-height);
    return {x,y,x+width,y+height};
}
RECT workspace(const MONITORINFOEXW& m) {
    return {m.rcMonitor.left,m.rcMonitor.top, m.rcMonitor.left+m.rcWork.right-m.rcWork.left,
            m.rcMonitor.top+m.rcWork.bottom-m.rcWork.top};
}
void position(HWND hwnd, RECT r) {
    SetWindowPos(hwnd,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,
                 SWP_ASYNCWINDOWPOS | SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOOWNERZORDER);
}
BOOL CALLBACK moveOne(HWND hwnd, LPARAM param) {
    auto& d=*reinterpret_cast<Destination*>(param);
    if (!IsWindowVisible(hwnd) || MonitorFromWindow(hwnd,MONITOR_DEFAULTTONULL)!=d.source) return TRUE;
    if (GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW)) return TRUE;
    wchar_t name[256]{};
    GetClassNameW(hwnd,name,256);
    static const wchar_t* const shell[]={L"Progman",L"WorkerW",L"Shell_TrayWnd",L"Shell_SecondaryTrayWnd",
        L"Windows.UI.Core.CoreWindow",L"XamlExplorerHostIslandWindow",L"MultitaskingViewFrame",
        L"NotifyIconOverflowWindow",L"TaskSwitcherWnd",L"ForegroundStaging",L"tooltips_class32",L"#32768"};
    for (auto s:shell) if (!wcscmp(s,name)) return TRUE;
    DWORD cloaked = 0;
    DwmGetWindowAttribute(hwnd,DWMWA_CLOAKED,&cloaked,sizeof(cloaked));
    WINDOWPLACEMENT placement{}; placement.length=sizeof(placement);
    if (cloaked || !GetWindowPlacement(hwnd,&placement)) return TRUE;
    if (IsIconic(hwnd) || IsZoomed(hwnd)) {
        placement.rcNormalPosition=fit(placement.rcNormalPosition,workspace(d.a),workspace(d.b));
        placement.ptMaxPosition=placement.ptMinPosition={-1,-1};
        placement.flags=(placement.flags & WPF_RESTORETOMAXIMIZED) | WPF_ASYNCWINDOWPLACEMENT;
        if (IsZoomed(hwnd)) position(hwnd,d.b.rcWork);
        else placement.showCmd=SW_SHOWMINNOACTIVE;
        SetWindowPlacement(hwnd,&placement);
    } else {
        RECT r{};
        if (GetWindowRect(hwnd,&r)) position(hwnd,fit(r,d.a.rcWork,d.b.rcWork));
    }
    return TRUE;
}
}
void moveWindows(const std::wstring& from, const std::wstring& to) {
    Destination d{from,to};
    EnumDisplayMonitors(nullptr,nullptr,getMonitor,reinterpret_cast<LPARAM>(&d));
    if (!d.source || !d.b.cbSize) throw std::runtime_error("Waiting for both desktop work areas");
    EnumWindows(moveOne,reinterpret_cast<LPARAM>(&d));
}
