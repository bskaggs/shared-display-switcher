#include "watcher.h"
#include <cstdio>
#include <memory>
#include <shlobj.h>

std::wstring localFile(const wchar_t* name) {
    static const std::wstring root=[] {
        PWSTR dir=nullptr;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&dir)))
            throw std::runtime_error("Cannot locate per-user app data");
        std::wstring p=std::wstring(dir)+L"\\G9 Display Switcher";
        CoTaskMemFree(dir);
        if (!CreateDirectoryW(p.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS)
            winCheck(GetLastError(),"Creating user settings directory");
        return p+L"\\";
    }();
    return root + name;
}
bool hasFlag(const wchar_t* name) {
    return GetFileAttributesW(localFile(name).c_str())!=INVALID_FILE_ATTRIBUTES;
}
void setFlag(const wchar_t* name,bool enabled) {
    auto path=localFile(name);
    if (!enabled) {
        if (!DeleteFileW(path.c_str()) && GetLastError()!=ERROR_FILE_NOT_FOUND)
            winCheck(GetLastError(),"Clearing saved state");
        return;
    }
    HANDLE h=CreateFileW(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (h==INVALID_HANDLE_VALUE) winCheck(GetLastError(),"Saving switch state");
    CloseHandle(h);
}
namespace {
using File=std::unique_ptr<FILE,decltype(&fclose)>;
File openFile(const std::wstring& path,const wchar_t* mode) {
    FILE* fp=nullptr;
    _wfopen_s(&fp,path.c_str(),mode);
    return File(fp,fclose);
}

struct Header { char magic[4]; uint32_t id,n,m; };
struct Options { uint32_t shared,keep,home,other; };
void readBytes(FILE* f,void* data,size_t size) {
    if (size && fread(data,1,size,f)!=size) throw std::runtime_error("Incomplete saved profile");
}
void writeBytes(FILE* f,const void* data,size_t size) {
    if (size && fwrite(data,1,size,f)!=size) throw std::runtime_error("Cannot write display profile");
}
std::wstring readText(FILE* f) {
    uint32_t n=0; readBytes(f,&n,sizeof(n));
    if (n>32767) throw std::runtime_error("Invalid saved monitor identity");
    std::wstring s(n,L'\0'); readBytes(f,s.data(),n*sizeof(wchar_t)); return s;
}
void writeText(FILE* f,const std::wstring& s) {
    uint32_t n=static_cast<uint32_t>(s.size()); writeBytes(f,&n,sizeof(n));
    writeBytes(f,s.data(),n*sizeof(wchar_t));
}
Profile readLayout(FILE* f,const Header& h) {
    if (h.n<2 || h.n>256 || !h.m || h.m>1024) throw std::runtime_error("Invalid saved layout size");
    Profile p; p.displayId=h.id;
    p.home.paths.resize(h.n); p.home.modes.resize(h.m);
    readBytes(f,p.home.paths.data(),h.n*sizeof(PathInfo));
    readBytes(f,p.home.modes.data(),h.m*sizeof(ModeInfo));
    for (auto& path:p.home.paths) p.home.source(path);
    return p;
}
}
Profile loadProfile() {
    auto f=openFile(localFile(L"profile.bin"),L"rb");
    if (!f) return {};
    Header h{}; readBytes(f.get(),&h,sizeof(h));
    if (memcmp(h.magic,"G9L2",4)) throw std::runtime_error("Unknown display profile version");
    auto p=readLayout(f.get(),h);
    Options opts{}; readBytes(f.get(),&opts,sizeof(opts));
    p.shared=opts.shared; p.keep=opts.keep; p.homeInput=opts.home; p.otherInput=opts.other;
    for (uint32_t i=0;i<h.n;++i) p.devices.push_back({readText(f.get()),readText(f.get()),readText(f.get())});
    if (!p.configured() || !p.homeInput || p.homeInput>65535 || p.otherInput>65535 ||
        p.homeInput==p.otherInput || fgetc(f.get())!=EOF) throw std::runtime_error("Invalid monitor settings");
    return p;
}
void storeProfile(const Profile& p) {
    if (!p.configured() || p.devices.size()!=p.home.paths.size()) throw std::runtime_error("Incomplete display settings");
    auto tmp=localFile(L"profile.tmp");
    Header h{{'G','9','L','2'},p.displayId,static_cast<uint32_t>(p.home.paths.size()),static_cast<uint32_t>(p.home.modes.size())};
    Options o{static_cast<uint32_t>(p.shared),static_cast<uint32_t>(p.keep),p.homeInput,p.otherInput};
    auto f=openFile(tmp,L"wb"); if (!f) throw std::runtime_error("Cannot open profile for writing");
    writeBytes(f.get(),&h,sizeof(h));
    writeBytes(f.get(),p.home.paths.data(),h.n*sizeof(PathInfo));
    writeBytes(f.get(),p.home.modes.data(),h.m*sizeof(ModeInfo));
    writeBytes(f.get(),&o,sizeof(o));
    for (const auto& d:p.devices) {writeText(f.get(),d.path);writeText(f.get(),d.serial);writeText(f.get(),d.name);}
    if (fclose(f.release())) throw std::runtime_error("Cannot finish saved profile");
    if (!MoveFileExW(tmp.c_str(),localFile(L"profile.bin").c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        winCheck(GetLastError(),"Replacing display profile");
}
void migrateLegacy() {
    if (hasFlag(L"profile.bin")) return;
    // Version 1 always captured the shared monitor at the desktop origin.
    // Its two input assignments are used only when importing that format.
    auto root=localFile(L"");
    root.resize(root.size()-1);
    auto legacy=root.substr(0,root.find_last_of(L'\\')+1)+L"G9InputWatcher\\";
    auto f=openFile(legacy+L"layout.bin",L"rb");
    if (!f) return;
    Header h{}; readBytes(f.get(),&h,sizeof(h));
    if (memcmp(h.magic,"G9L1",4) || h.n!=2) return;
    Profile p=readLayout(f.get(),h);
    p.devices=identify(p.home.paths);
    const auto pos=p.home.source(p.home.paths[0]).position;
    p.shared=(pos.x==0 && pos.y==0) ? 0:1; p.keep=1-p.shared;
    p.homeInput=0x11; p.otherInput=0x12;
    for (auto file:{L"away.flag",L"paused.flag"}) setFlag(file,GetFileAttributesW((legacy+file).c_str())!=INVALID_FILE_ATTRIBUTES);
    if (GetFileAttributesW((legacy+L"tray.log").c_str())!=INVALID_FILE_ATTRIBUTES)
        CopyFileW((legacy+L"tray.log").c_str(),localFile(L"tray.log").c_str(),TRUE);
    storeProfile(p);
}
void logEvent(const std::wstring& s) {
    const auto path=localFile(L"tray.log");
    WIN32_FILE_ATTRIBUTE_DATA attr{};
    if (GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&attr) && attr.nFileSizeLow>131072)
        MoveFileExW(path.c_str(),localFile(L"tray.previous.log").c_str(),MOVEFILE_REPLACE_EXISTING);
    auto f=openFile(path,L"a, ccs=UTF-8");
    if (!f) return;
    SYSTEMTIME t{}; GetLocalTime(&t);
    fwprintf(f.get(),L"%04u-%02u-%02u %02u:%02u:%02u %ls\n",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,s.c_str());
}
