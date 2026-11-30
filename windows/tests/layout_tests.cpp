#include "../restore_internal.h"
#include <cstdio>
namespace {
void expect(bool value,const char* reason) { if (!value) throw std::runtime_error(reason); }
void add(Layout& l,DWORD gpu,DWORD target,DWORD desktop,LONG x,LONG y) {
    PathInfo p{}; p.flags=DISPLAYCONFIG_PATH_ACTIVE|DISPLAYCONFIG_PATH_SUPPORT_VIRTUAL_MODE;
    p.sourceInfo.adapterId=p.targetInfo.adapterId={gpu,0};
    p.targetInfo.id=target; p.sourceInfo.id=desktop;
    UINT32 first=static_cast<UINT32>(l.modes.size());
    p.sourceInfo.modeInfoIdx=(first<<16)|0xffff;
    p.targetInfo.modeInfoIdx=((first+1)<<16)|(first+2);
    p.targetInfo.refreshRate={100,1};
    ModeInfo s{}; s.infoType=DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
    s.adapterId=p.sourceInfo.adapterId; s.id=desktop; s.sourceMode.width=1280; s.sourceMode.height=720; s.sourceMode.position={x,y};
    ModeInfo t{}; t.infoType=DISPLAYCONFIG_MODE_INFO_TYPE_TARGET; t.adapterId=p.targetInfo.adapterId; t.id=target;
    auto d=t; d.infoType=DISPLAYCONFIG_MODE_INFO_TYPE_DESKTOP_IMAGE;
    l.modes.insert(l.modes.end(),{s,t,d}); l.paths.push_back(p);
}
Monitor mon(const wchar_t* path,const wchar_t* serial) {return {path,serial,L"Identical model"};}
}
int main() {
    try {
        // The shared screen is between two other screens, one on a different GPU.
        // Both GPUs use source 0 and target 1 independently.
        Profile p; p.shared=0;p.keep=1;p.devices={mon(L"A",L"serialA"),mon(L"B",L"serialB"),mon(L"C",L"serialC")};
        add(p.home,1,1,0,0,0); add(p.home,2,1,0,-1280,0); add(p.home,1,2,1,1280,0);
        auto away=p.home.without(0,1);
        expect(away.paths.size()==2 && away.paths[0].targetInfo.adapterId.LowPart==2,"cross-GPU keep");
        expect(away.source(away.paths[0]).position.x==0 && away.source(away.paths[1]).position.x==1280,"bridge removed and gap closed");
        // Reboot changed both adapter LUIDs and one target ID. The shared panel
        // moved ports, so its unique EDID serial must match its new device path.
        Layout fresh=p.home; for (auto& path:fresh.paths) {
            path.sourceInfo.adapterId.LowPart+=10; path.targetInfo.adapterId.LowPart+=10;
        }
        fresh.paths[0].targetInfo.id=7;
        std::vector<DisplayRoutes> routes; for (auto path:fresh.paths) routes.push_back({{path}});
        auto names=p.devices; names[0].path=L"new-A";
        auto restored=composeHome(p,away,{names[1],names[2]},names,routes);
        expect(restored.paths.size()==3 && restored.paths[0].targetInfo.id==7 &&
               restored.paths[1].sourceInfo.adapterId.LowPart==12,"independent adapter and port rebinding");
        expect(restored.source(restored.paths[1]).position.x==-1280 && restored.source(restored.paths[2]).position.x==1280,"home positions restored");
        for (const auto& path:restored.paths) {
            auto& m=restored.modes.at(path.sourceInfo.modeInfoIdx>>16);
            expect(m.adapterId.LowPart==path.sourceInfo.adapterId.LowPart && m.id==path.sourceInfo.id,"source mode identity");
        }
        // One unrelated panel was removed and a different one connected while away.
        auto changed=away.subset({0}); add(changed,13,4,0,1280,0);
        names.push_back(mon(L"D",L"serialD")); routes.push_back({{changed.paths.back()}});
        restored=composeHome(p,changed,{names[1],names[3]},names,routes);
        expect(restored.paths.size()==3 && restored.paths[0].targetInfo.id==4,"new panel preserved");
        expect(match(names,mon(L"B",L"serialB"))==1,"identical models distinguished");
        auto duplicates=std::vector<Monitor>{mon(L"P1",L"same"),mon(L"P2",L"same")};
        expect(match(duplicates,mon(L"unknown",L"same"))<0 && match(duplicates,duplicates[1])==1,"ambiguous serial refused");
        puts("PASS: extra screen, disconnected bridge, multi-GPU IDs, port change, hot-plug and identical models.");
        return 0;
    } catch(const std::exception& e) {fprintf(stderr,"%s\n",e.what());return 1;}
}
