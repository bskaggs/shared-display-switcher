#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

using PathInfo = DISPLAYCONFIG_PATH_INFO;
using ModeInfo = DISPLAYCONFIG_MODE_INFO;
struct Monitor {
    std::wstring path, serial, name;
};
std::vector<Monitor> identify(const std::vector<PathInfo>& paths);
int match(const std::vector<Monitor>& devices, const Monitor& wanted);
struct Layout {
    std::vector<PathInfo> paths;
    std::vector<ModeInfo> modes;
    static Layout query(bool saved=false, bool all=false);
    DISPLAYCONFIG_SOURCE_MODE source(const PathInfo& path) const;
    Layout primary(int index) const;
    Layout subset(const std::vector<int>& indices) const;
    Layout without(int shared, int keep) const;
    void closeGaps(int primaryIndex);
    void apply(bool validateOnly=false) const;
};
struct Profile {
    uint32_t displayId=0, homeInput=0, otherInput=0;
    size_t shared=0, keep=0;
    Layout home;
    std::vector<Monitor> devices;
    bool configured() const { return devices.size()>=2 && shared<devices.size() && keep<devices.size() && shared!=keep; }
    Layout restoreLayout(const Layout& live) const;
};
bool sameDesktop(const Layout& a,const Layout& b);
bool separate(const Layout& l,int a,int b);
std::wstring sourceName(const PathInfo& path);
void moveWindows(const std::wstring& from,const std::wstring& to);
std::wstring localFile(const wchar_t* name);
Profile loadProfile();
void storeProfile(const Profile& profile);
void migrateLegacy();
void setFlag(const wchar_t* name,bool enabled);
bool hasFlag(const wchar_t* name);
void logEvent(const std::wstring& message);
void winCheck(LONG error,const char* operation);
struct MonitorInput {
    using Query=void* (__cdecl*)(uint32_t);
    HMODULE library=nullptr;
    Query query=nullptr;
    HANDLE physical=nullptr;
    uint32_t nativeId=0;
    std::wstring boundSource;
    void initialize();
    uint32_t displayId(const std::wstring& source);
    unsigned readNvidia(uint32_t id);
    void bindSource(const std::wstring& source);
    unsigned read(uint32_t savedId);
    ~MonitorInput();
};
bool showSettings(HWND owner,Profile& profile);
