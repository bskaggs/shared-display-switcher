#include "watcher.h"
#include <setupapi.h>
#include <array>
#include <cwchar>

static std::wstring serialFromEdid(const wchar_t* interfacePath) {
    HDEVINFO devices=SetupDiCreateDeviceInfoList(nullptr,nullptr);
    if (devices==INVALID_HANDLE_VALUE) return {};
    SP_DEVICE_INTERFACE_DATA interfaceData{sizeof(SP_DEVICE_INTERFACE_DATA)};
    SP_DEVINFO_DATA device{sizeof(SP_DEVINFO_DATA)};
    DWORD needed=0;
    std::array<BYTE,512> edid{};
    DWORD length=static_cast<DWORD>(edid.size()), type=0;
    bool read=false;
    if (SetupDiOpenDeviceInterfaceW(devices,interfacePath,0,&interfaceData)) {
        SetupDiGetDeviceInterfaceDetailW(devices,&interfaceData,nullptr,0,&needed,&device);
        HKEY key=SetupDiOpenDevRegKey(devices,&device,DICS_FLAG_GLOBAL,0,DIREG_DEV,KEY_READ);
        if (key!=INVALID_HANDLE_VALUE) {
            auto rc=RegQueryValueExW(key,L"EDID",nullptr,&type,edid.data(),&length);
            if (rc==ERROR_MORE_DATA && length<=32768) {
                std::vector<BYTE> full(length);
                rc=RegQueryValueExW(key,L"EDID",nullptr,&type,full.data(),&length);
                if (!rc && length>=128) std::copy_n(full.begin(),128,edid.begin());
            }
            read=!rc && type==REG_BINARY && length>=128;
            RegCloseKey(key);
        }
    }
    SetupDiDestroyDeviceInfoList(devices);
    if (!read || edid[0]!=0 || edid[1]!=255) return {};
    unsigned sum=0; for (int i=0;i<128;++i) sum+=edid[i];
    if (sum%256) return {};
    std::wstring serial;
    for (int i=54;i<=108;i+=18) {
        if (edid[i] || edid[i+1] || edid[i+2] || edid[i+3]!=0xff) continue;
        for (int j=i+5;j<i+18 && edid[j]>=32 && edid[j]<127;++j)
            serial.push_back(edid[j]);
        while (!serial.empty() && serial.back()==L' ') serial.pop_back();
        if (!serial.empty()) break;
    }
    uint32_t number=0; memcpy(&number,&edid[12],sizeof(number));
    if (serial.empty() && number && number!=UINT32_MAX) serial=std::to_wstring(number);
    if (serial.empty()) return {};
    wchar_t prefix[16]{};
    swprintf_s(prefix,L"%02X%02X%02X%02X-",edid[8],edid[9],edid[10],edid[11]);
    return std::wstring(prefix)+serial;
}
Monitor identifyPath(const PathInfo& p) {
    DISPLAYCONFIG_TARGET_DEVICE_NAME name{};
    name.header={DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME,sizeof(name),p.targetInfo.adapterId,p.targetInfo.id};
    winCheck(DisplayConfigGetDeviceInfo(&name.header),"Looking up physical monitor");
    if (!*name.monitorDevicePath) throw std::runtime_error("Monitor identity is unavailable");
    return {name.monitorDevicePath,serialFromEdid(name.monitorDevicePath),
            *name.monitorFriendlyDeviceName ? name.monitorFriendlyDeviceName : L"Display"};
}
std::vector<Monitor> identify(const std::vector<PathInfo>& paths) {
    std::vector<Monitor> result;
    for (const auto& p:paths) result.push_back(identifyPath(p));
    // Some manufacturers reuse a placeholder serial. In that case keep the
    // individual Windows device paths as the only usable identities.
    std::vector<bool> repeated(result.size());
    for (size_t i=0;i<result.size();++i) for (size_t j=i+1;j<result.size();++j) {
        if (!result[i].serial.empty() && !_wcsicmp(result[i].serial.c_str(),result[j].serial.c_str()))
            repeated[i]=repeated[j]=true;
    }
    for (size_t i=0;i<result.size();++i) if (repeated[i]) result[i].serial.clear();
    return result;
}
int match(const std::vector<Monitor>& devices,const Monitor& wanted) {
    int serialIndex=-1, serialCount=0;
    for (size_t i=0;i<devices.size();++i) {
        const auto& d=devices[i];
        const bool serialMatch=!wanted.serial.empty() && !_wcsicmp(d.serial.c_str(),wanted.serial.c_str());
        if (!wanted.path.empty() && !_wcsicmp(d.path.c_str(),wanted.path.c_str()) &&
            (wanted.serial.empty() || d.serial.empty() || serialMatch)) return static_cast<int>(i);
        if (serialMatch) { serialIndex=static_cast<int>(i); ++serialCount; }
    }
    return serialCount==1 ? serialIndex : -1;
}
