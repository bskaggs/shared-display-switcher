#include "watcher.h"
#include <array>
#include <physicalmonitorenumerationapi.h>
#include <lowlevelmonitorconfigurationapi.h>

namespace {
struct I2cRequest {
    uint32_t version, mask;
    uint8_t isDdc, address;
    uint8_t* reg;
    uint32_t regSize;
    uint8_t* data;
    uint32_t length, deprecatedSpeed, speed;
    uint8_t port;
    uint32_t portSet;
};
static_assert(sizeof(I2cRequest) == 64);
template<class Fn> Fn bind(MonitorInput::Query query, uint32_t key) {
    auto fn = reinterpret_cast<Fn>(query(key));
    if (!fn) throw std::runtime_error("NVIDIA display interface unavailable");
    return fn;
}
void nvCheck(int rc, const char* operation) {
    if (rc) throw std::runtime_error(std::string(operation) + " (" + std::to_string(rc) + ")");
}
}
void MonitorInput::initialize() {
    if (query) return;
    if (!library) library = LoadLibraryExW(L"nvapi64.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) throw std::runtime_error("Waiting for the NVIDIA display driver");
    auto get = reinterpret_cast<Query>(GetProcAddress(library,"nvapi_QueryInterface"));
    if (!get) throw std::runtime_error("NVIDIA display interface unavailable");
    nvCheck(bind<int(__cdecl*)()>(get,0x0150e828)(), "Initializing NVIDIA driver");
    query = get;
}
uint32_t MonitorInput::displayId(const std::wstring& source) {
    initialize();
    uint32_t id{};
    std::string narrow;
    for (wchar_t ch : source) {
        if (ch > 127) throw std::runtime_error("Invalid GDI display name");
        narrow.push_back(static_cast<char>(ch));
    }
    using Lookup = int(__cdecl*)(const char*, uint32_t*);
    nvCheck(bind<Lookup>(query,0xae457190)(narrow.c_str(),&id),"Looking up G9 output");
    return id;
}
unsigned MonitorInput::readNvidia(uint32_t id) {
    initialize();
    using Output = int(__cdecl*)(uint32_t, void**, uint32_t*);
    using Transfer = int(__cdecl*)(void*, I2cRequest*);
    void* gpu = nullptr;
    I2cRequest req{};
    nvCheck(bind<Output>(query,0x112ba1a5)(id,&gpu,&req.mask),"Resolving G9 port");
    req.version = sizeof(req) | (3U << 16);
    req.isDdc = 1; req.address = 0x6e; req.deprecatedSpeed = 0xffff;
    // DDC/CI Get VCP Feature 0x60 (input source).
    uint8_t command[] = {0x51,0x82,0x01,0x60,0};
    command[4] = req.address ^ command[0] ^ command[1] ^ command[2] ^ command[3];
    req.data = command; req.length = sizeof(command);
    nvCheck(bind<Transfer>(query,0xe812eb07)(gpu,&req),"Reading G9 input request");
    Sleep(55);
    std::array<uint8_t,11> reply{};
    req.data = reply.data(); req.length = static_cast<uint32_t>(reply.size());
    nvCheck(bind<Transfer>(query,0x2fde12c5)(gpu,&req),"Reading G9 input reply");
    uint8_t sum = 0x50;
    for (auto b : reply) sum ^= b;
    constexpr uint8_t header[] = {0x6e,0x88,2,0,0x60};
    if (sum || req.length != reply.size() || std::memcmp(reply.data(),header,sizeof(header)))
        throw std::runtime_error("Waiting for a complete G9 input reply");
    return (unsigned(reply[8]) << 8) | reply[9];
}
namespace {
struct Lookup { const std::wstring& source; HMONITOR handle=nullptr; };
BOOL CALLBACK findView(HMONITOR h,HDC,LPRECT,LPARAM value) {
    auto& search=*reinterpret_cast<Lookup*>(value);
    MONITORINFOEXW info{}; info.cbSize=sizeof(info);
    if (GetMonitorInfoW(h,&info) && search.source==info.szDevice) { search.handle=h; return FALSE; }
    return TRUE;
}
}
void MonitorInput::bindSource(const std::wstring& source) {
    if (source==boundSource && (nativeId || physical)) return;
    if (physical) { DestroyPhysicalMonitor(physical); physical=nullptr; }
    boundSource.clear(); nativeId=0;
    try { nativeId=displayId(source); } catch (const std::runtime_error&) { }
    if (!nativeId) {
        Lookup lookup{source}; EnumDisplayMonitors(nullptr,nullptr,findView,reinterpret_cast<LPARAM>(&lookup));
        DWORD count=0; PHYSICAL_MONITOR p{};
        if (!lookup.handle || !GetNumberOfPhysicalMonitorsFromHMONITOR(lookup.handle,&count) || count!=1 ||
            !GetPhysicalMonitorsFromHMONITOR(lookup.handle,1,&p))
            throw std::runtime_error("This display does not expose a unique DDC/CI connection");
        physical=p.hPhysicalMonitor;
    }
    boundSource=source;
}
unsigned MonitorInput::read(uint32_t savedId) {
    if (nativeId || (!physical && savedId)) return readNvidia(nativeId ? nativeId:savedId);
    DWORD code=0,maximum=0;
    if (!physical || !GetVCPFeatureAndVCPFeatureReply(physical,0x60,nullptr,&code,&maximum)) {
        if (physical) { DestroyPhysicalMonitor(physical); physical=nullptr; }
        boundSource.clear();
        throw std::runtime_error("Monitor input is unavailable over Windows DDC/CI");
    }
    if (!code || code>65535) throw std::runtime_error("Monitor reported an invalid input");
    return code;
}
MonitorInput::~MonitorInput() {
    if (physical) DestroyPhysicalMonitor(physical);
    if (library) FreeLibrary(library);
}
