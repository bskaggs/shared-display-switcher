#include "watcher.h"
#include <cwchar>

static_assert(sizeof(PathInfo) == 72 && sizeof(ModeInfo) == 64, "Unexpected Windows display ABI");
constexpr UINT32 virtualPath = DISPLAYCONFIG_PATH_SUPPORT_VIRTUAL_MODE;
constexpr UINT32 invalid16 = 0xffff;

void winCheck(LONG error, const char* operation) {
    if (error) throw std::runtime_error(std::string(operation) + " (" + std::to_string(error) + ")");
}

Layout Layout::query(bool saved,bool all) {
    UINT32 flags = (saved ? QDC_DATABASE_CURRENT : (all ? QDC_ALL_PATHS : QDC_ONLY_ACTIVE_PATHS))
        | QDC_VIRTUAL_MODE_AWARE | QDC_VIRTUAL_REFRESH_RATE_AWARE;
    for (int attempt = 0; attempt < 6; ++attempt) {
        UINT32 n = 0, m = 0;
        winCheck(GetDisplayConfigBufferSizes(flags, &n, &m), "Getting display buffer sizes");
        Layout l;
        l.paths.resize(n); l.modes.resize(m);
        DISPLAYCONFIG_TOPOLOGY_ID topology{};
        LONG rc = QueryDisplayConfig(flags, &n, l.paths.data(), &m, l.modes.data(), saved ? &topology : nullptr);
        if (rc == ERROR_INSUFFICIENT_BUFFER) continue;
        winCheck(rc, "Reading display configuration");
        l.paths.resize(n); l.modes.resize(m);
        return l;
    }
    throw std::runtime_error("Displays are changing");
}

std::wstring sourceName(const PathInfo& p) {
    DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
    name.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(name), p.sourceInfo.adapterId, p.sourceInfo.id};
    winCheck(DisplayConfigGetDeviceInfo(&name.header), "Looking up desktop source");
    return name.viewGdiDeviceName;
}
static UINT32 sourceIndex(const PathInfo& p) {
    return p.flags & virtualPath ? p.sourceInfo.modeInfoIdx >> 16 : p.sourceInfo.modeInfoIdx;
}
DISPLAYCONFIG_SOURCE_MODE Layout::source(const PathInfo& p) const {
    const auto& m = modes.at(sourceIndex(p));
    if (m.infoType != DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) throw std::runtime_error("Missing desktop mode");
    return m.sourceMode;
}
Layout Layout::primary(int index) const {
    Layout result = *this;
    const POINTL offset = source(paths.at(index)).position;
    for (auto& m : result.modes) if (m.infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
        m.sourceMode.position.x -= offset.x;
        m.sourceMode.position.y -= offset.y;
    }
    return result;
}

bool separate(const Layout& l,int a,int b) {
    if (a<0 || b<0 || a==b) return false;
    const auto x=l.source(l.paths.at(a)).position, y=l.source(l.paths.at(b)).position;
    return x.x!=y.x || x.y!=y.y;
}
Layout Layout::subset(const std::vector<int>& indices) const {
    Layout result;
    std::vector<UINT32> used(modes.size(),UINT32_MAX);
    auto append=[&](UINT32 index) {
        auto& mapped=used.at(index);
        if (mapped==UINT32_MAX) {
            mapped=static_cast<UINT32>(result.modes.size());
            result.modes.push_back(modes.at(index));
        }
        return mapped;
    };
    for (int index:indices) {
        auto p=paths.at(index);
        const UINT32 src=append(sourceIndex(p));
        if (p.flags & virtualPath) {
            UINT32 desktop=p.targetInfo.modeInfoIdx & invalid16;
            UINT32 timing=p.targetInfo.modeInfoIdx >> 16;
            if (desktop!=invalid16) desktop=append(desktop);
            if (timing!=invalid16) timing=append(timing);
            p.sourceInfo.modeInfoIdx=(src<<16)|invalid16;
            p.targetInfo.modeInfoIdx=(timing<<16)|desktop;
        } else {
            p.sourceInfo.modeInfoIdx=src;
            p.targetInfo.modeInfoIdx=append(p.targetInfo.modeInfoIdx);
        }
        result.paths.push_back(p);
    }
    return result;
}
// The shared monitor can be the bridge between two displays. Move a stranded
// display to the closest usable edge, leaving already connected screens in place.
void Layout::closeGaps(int anchor) {
    std::vector<UINT32> placed{sourceIndex(paths.at(anchor))}, pending;
    for (const auto& path:paths) {
        auto n=sourceIndex(path);
        if (n!=placed.front() && std::find(pending.begin(),pending.end(),n)==pending.end()) pending.push_back(n);
    }
    auto box=[&](UINT32 i) {
        const auto& s=modes.at(i).sourceMode;
        return RECT{s.position.x,s.position.y,s.position.x+LONG(s.width),s.position.y+LONG(s.height)};
    };
    while (!pending.empty()) {
        double best=1e100; size_t take=0; POINT offset{};
        for (size_t i=0;i<pending.size();++i) {
            auto r=box(pending[i]);
            for (auto neighbor:placed) {
                auto a=box(neighbor);
                LONG dx=std::clamp(0L,a.left-r.right+1,a.right-r.left-1);
                LONG dy=std::clamp(0L,a.top-r.bottom+1,a.bottom-r.top-1);
                POINT options[]={{a.right-r.left,dy},{a.left-r.right,dy},{dx,a.bottom-r.top},{dx,a.top-r.bottom},
                    {a.right-r.left,a.top-r.top},{a.left-r.right,a.top-r.top},
                    {a.left-r.left,a.top-r.bottom},{a.left-r.left,a.bottom-r.top}};
                for (auto shift:options) {
                    RECT candidate=r; OffsetRect(&candidate,shift.x,shift.y);
                    bool clear=true;
                    for (auto n:placed) { RECT intersection{},b=box(n); if (IntersectRect(&intersection,&candidate,&b)) {clear=false;break;} }
                    double distance=double(shift.x)*shift.x+double(shift.y)*shift.y;
                    if (clear && distance<best) {best=distance; take=i; offset=shift;}
                }
            }
        }
        if (best==1e100) throw std::runtime_error("Cannot arrange remaining displays");
        auto index=pending[take];
        modes[index].sourceMode.position.x+=offset.x;
        modes[index].sourceMode.position.y+=offset.y;
        placed.push_back(index); pending.erase(pending.begin()+take);
    }
}
Layout Layout::without(int shared,int keep) const {
    if (!separate(*this,shared,keep)) throw std::runtime_error("Extend the desktop across the two selected displays");
    Layout positioned=primary(keep);
    std::vector<int> indices;
    for (int i=0;i<static_cast<int>(paths.size());++i) if (i!=shared) indices.push_back(i);
    Layout result=positioned.subset(indices);
    result.closeGaps(static_cast<int>(std::find(indices.begin(),indices.end(),keep)-indices.begin()));
    return result;
}
static bool sameAdapter(LUID a, LUID b) {
    return a.LowPart == b.LowPart && a.HighPart == b.HighPart;
}
bool sameDesktop(const Layout& a, const Layout& b) {
    if (a.paths.size() != b.paths.size()) return false;
    for (const auto& p : a.paths) {
        auto it = std::find_if(b.paths.begin(), b.paths.end(), [&](const auto& q) {
            return sameAdapter(p.targetInfo.adapterId,q.targetInfo.adapterId) && p.targetInfo.id == q.targetInfo.id;
        });
        if (it == b.paths.end()) return false;
        const auto x = a.source(p), y = b.source(*it);
        const auto r = p.targetInfo.refreshRate, s = it->targetInfo.refreshRate;
        if (x.width != y.width || x.height != y.height || x.position.x != y.position.x ||
            x.position.y != y.position.y || p.targetInfo.rotation != it->targetInfo.rotation ||
            uint64_t(r.Numerator) * s.Denominator != uint64_t(s.Numerator) * r.Denominator) return false;
    }
    return true;
}
void Layout::apply(bool validateOnly) const {
    auto* p = const_cast<PathInfo*>(paths.data());
    auto* m = const_cast<ModeInfo*>(modes.data());
    UINT32 n = static_cast<UINT32>(paths.size()), k = static_cast<UINT32>(modes.size());
    UINT32 base = SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_VIRTUAL_MODE_AWARE | SDC_VIRTUAL_REFRESH_RATE_AWARE;
    winCheck(SetDisplayConfig(n,p,k,m,base | SDC_VALIDATE), "Validating monitor layout");
    if (!validateOnly) winCheck(SetDisplayConfig(n,p,k,m,base | SDC_APPLY | SDC_SAVE_TO_DATABASE), "Saving monitor layout");
}
