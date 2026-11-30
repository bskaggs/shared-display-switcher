#include "restore_internal.h"
#include <map>
#include <tuple>
namespace {
uint64_t adapterKey(LUID a) { return (uint64_t(uint32_t(a.HighPart))<<32)|a.LowPart; }
using Endpoint=std::pair<uint64_t,UINT32>;
Endpoint targetKey(const PathInfo& p){return {adapterKey(p.targetInfo.adapterId),p.targetInfo.id};}
Endpoint sourceKey(const PathInfo& p){return {adapterKey(p.sourceInfo.adapterId),p.sourceInfo.id};}
}
Layout composeHome(const Profile& profile,const Layout& live,const std::vector<Monitor>& active,
                          const std::vector<Monitor>& names,const std::vector<DisplayRoutes>& targets) {
    const auto& devices=profile.devices;
    const auto& home=profile.home;
    const size_t shared=profile.shared, keep=profile.keep;
    const int visible=match(active,devices.at(keep));
    if (visible<0) throw std::runtime_error("Waiting for the monitor that stays active");
    // Include every live extra display, even one plugged in while the shared
    // screen was away. Disconnected, unselected screens stay disconnected.
    struct Entry { const Layout* layout; int index; const Monitor* monitor; bool fromLive; };
    std::vector<Entry> entries;
    for (int i=0;i<static_cast<int>(live.paths.size());++i) {
        if (match(devices,active[i])<0) entries.push_back({&live,i,&active[i],true});
    }
    int homePrimary=-1;
    for (size_t i=0;i<devices.size();++i) {
        if (i!=shared && match(active,devices[i])<0) continue;
        if (i==shared) homePrimary=static_cast<int>(entries.size());
        entries.push_back({&home,static_cast<int>(i),&devices[i],false});
    }
    const auto liveKeep=live.source(live.paths[visible]).position;
    const auto homeKeep=home.source(home.paths.at(keep)).position;
    Layout result;
    std::map<std::tuple<bool,uint64_t,UINT32>,Endpoint> mappedSources;
    std::map<Endpoint,UINT32> sourceModes;
    for (const auto& e:entries) {
        int t=match(names,*e.monitor);
        if (t<0) throw std::runtime_error("Waiting for the saved physical display connection");
        const auto& routes=targets[t].routes;
        const auto piece=e.layout->subset({e.index});
        auto p=piece.paths.front();
        const auto prior=sourceKey(p);
        auto group=std::make_tuple(e.fromLive,prior.first,prior.second);
        auto previous=mappedSources.find(group);
        const PathInfo* best=nullptr;
        int bestScore=-1;
        for (const auto& route:routes) {
            const auto dest=sourceKey(route);
            if (previous!=mappedSources.end() ? dest!=previous->second : sourceModes.count(dest)!=0) continue;
            int score=(route.sourceInfo.id==p.sourceInfo.id ? 4:0)+((route.flags&DISPLAYCONFIG_PATH_ACTIVE)?2:0);
            if (score>bestScore) { best=&route; bestScore=score; }
        }
        if (!best) throw std::runtime_error("No compatible desktop source for a saved display");
        const auto freshSource=sourceKey(*best);
        mappedSources[group]=freshSource;
        p.sourceInfo.adapterId=best->sourceInfo.adapterId; p.sourceInfo.id=best->sourceInfo.id;
        p.targetInfo.adapterId=best->targetInfo.adapterId; p.targetInfo.id=best->targetInfo.id;
        const UINT32 mask=0xffff;
        auto add=[&](UINT32 i) {
            if (i==mask || i==UINT32_MAX) return i;
            auto m=piece.modes.at(i);
            if (m.infoType==DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
                auto known=sourceModes.find(freshSource);
                if (known!=sourceModes.end()) return known->second;
                m.adapterId=p.sourceInfo.adapterId; m.id=p.sourceInfo.id;
                if (e.fromLive) {
                    m.sourceMode.position.x+=homeKeep.x-liveKeep.x;
                    m.sourceMode.position.y+=homeKeep.y-liveKeep.y;
                }
                sourceModes[freshSource]=static_cast<UINT32>(result.modes.size());
            } else {
                m.adapterId=p.targetInfo.adapterId; m.id=p.targetInfo.id;
            }
            result.modes.push_back(m);
            return static_cast<UINT32>(result.modes.size()-1);
        };
        if (p.flags&DISPLAYCONFIG_PATH_SUPPORT_VIRTUAL_MODE) {
            p.sourceInfo.modeInfoIdx=(add(p.sourceInfo.modeInfoIdx>>16)<<16)|mask;
            auto desktop=add(p.targetInfo.modeInfoIdx&mask);
            auto timing=add(p.targetInfo.modeInfoIdx>>16);
            p.targetInfo.modeInfoIdx=(timing<<16)|desktop;
        } else {
            p.sourceInfo.modeInfoIdx=add(p.sourceInfo.modeInfoIdx);
            p.targetInfo.modeInfoIdx=add(p.targetInfo.modeInfoIdx);
        }
        result.paths.push_back(p);
    }
    if (homePrimary<0) throw std::runtime_error("Shared display is unavailable");
    result=result.primary(homePrimary);
    if (entries.size()!=devices.size() || std::any_of(entries.begin(),entries.end(),[](const Entry& e){return e.fromLive;}))
        result.closeGaps(homePrimary);
    return result;
}
Layout Profile::restoreLayout(const Layout& live) const {
    if (!configured()) throw std::runtime_error("Choose displays in Configure displays");
    const auto active=identify(live.paths);
    const int visible=match(active,devices.at(keep));
    if (visible<0) throw std::runtime_error("Waiting for the display that stays active");

    // A GPU's LUID can change at boot. Resolve each saved physical target
    // independently, including the shared target while its desktop is disabled.
    const auto all=Layout::query(false,true);
    std::vector<DisplayRoutes> targets;
    std::vector<Monitor> names;
    std::map<Endpoint,size_t> catalog;
    for (const auto& route:all.paths) {
        auto key=targetKey(route);
        auto found=catalog.find(key);
        if (found==catalog.end()) {
            try { auto id=identify({route}); names.push_back(std::move(id.front())); }
            catch (const std::runtime_error&) { continue; }
            catalog[key]=targets.size();
            targets.push_back({{route}});
        } else targets[found->second].routes.push_back(route);
    }

    return composeHome(*this,live,active,names,targets);
}
