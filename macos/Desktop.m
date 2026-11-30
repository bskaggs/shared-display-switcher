#import "Desktop.h"
#import <dlfcn.h>
#import <IOKit/IOKitLib.h>
#import "WatchPolicy.h"

typedef CGError (*DisplayList)(uint32_t, CGDirectDisplayID *, uint32_t *);
typedef CGError (*ConfigureEnabled)(CGDisplayConfigRef, CGDirectDisplayID, bool);

extern CFDictionaryRef CoreDisplay_DisplayCreateInfoDictionary(CGDirectDisplayID display);

static NSString *DesktopTextSerial(CGDirectDisplayID screen) {
    NSDictionary *info = CFBridgingRelease(CoreDisplay_DisplayCreateInfoDictionary(screen));
    NSString *location = info[@"IODisplayLocation"];
    if (![location isKindOfClass:NSString.class]) return nil;
    io_registry_entry_t entry = IORegistryEntryCopyFromPath(kIOMainPortDefault, (__bridge CFStringRef)location);
    if (!entry) return nil;
    NSDictionary *attrs = CFBridgingRelease(IORegistryEntrySearchCFProperty(entry, kIOServicePlane,
        CFSTR("DisplayAttributes"), kCFAllocatorDefault, kIORegistryIterateRecursively));
    IOObjectRelease(entry);
    return attrs[@"ProductAttributes"][@"AlphanumericSerialNumber"];
}

CGDirectDisplayID FindExternalDisplay(NSDictionary *profile) {
    // The public online list omits a software-disabled display.
    DisplayList list = (DisplayList)dlsym(RTLD_DEFAULT, "CGSGetDisplayList");
    CGDirectDisplayID ids[64], found = 0;
    uint32_t count = 0;
    if (!profile || !list || list(64, ids, &count) != kCGErrorSuccess) return 0;
    for (uint32_t i = 0; i < count; i++) {
        CGDirectDisplayID screen = ids[i];
        uint32_t vendor = CGDisplayVendorNumber(screen), model = CGDisplayModelNumber(screen);
        if (CGDisplayIsBuiltin(screen) || vendor != [profile[@"vendor"] unsignedIntValue] ||
            model != [profile[@"model"] unsignedIntValue]) continue;
        NSString *serial = [profile[@"serial"] length] ? DesktopTextSerial(screen) : nil;
        if (!MatchesDisplay(profile, DisplayProfile(serial, vendor, model, CGDisplaySerialNumber(screen)))) continue;
        if (found) return 0;
        found = screen;
    }
    return found;
}

BOOL HasIndependentDesktop(CGDirectDisplayID target) {
    CGDirectDisplayID ids[64];
    uint32_t count = 0;
    if (CGGetActiveDisplayList(64, ids, &count) != kCGErrorSuccess) return NO;
    for (uint32_t i = 0; i < count; i++) {
        if (ids[i] != target && !CGDisplayIsAsleep(ids[i]) && !CGDisplayIsInMirrorSet(ids[i])) return YES;
    }
    return NO;
}

BOOL SetDesktopEnabled(CGDirectDisplayID target, BOOL enabled) {
    ConfigureEnabled configure = (ConfigureEnabled)dlsym(RTLD_DEFAULT, "CGSConfigureDisplayEnabled");
    if (!target || !configure || CGDisplayIsBuiltin(target)) return NO;
    if (!enabled && (!HasIndependentDesktop(target) || CGDisplayIsInMirrorSet(target))) return NO;
    CGDisplayConfigRef txn = NULL;
    if (CGBeginDisplayConfiguration(&txn) != kCGErrorSuccess) return NO;
    if (configure(txn, target, enabled) != kCGErrorSuccess) {
        CGCancelDisplayConfiguration(txn);
        return NO;
    }
    return CGCompleteDisplayConfiguration(txn, kCGConfigureForAppOnly) == kCGErrorSuccess;
}
