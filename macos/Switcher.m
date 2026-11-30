#import <AppKit/AppKit.h>
#import <os/log.h>
#import "Desktop.h"
#import "MonitorInput.h"
#import "WatchPolicy.h"

static const NSTimeInterval readGrace = 10;

@interface Switcher : NSObject <NSApplicationDelegate, NSMenuDelegate>
@end

@implementation Switcher {
    NSStatusItem *item;
    NSMenuItem *stateLine, *learnItem, *pauseItem;
    NSMenu *displaysMenu;
    NSArray<MonitorInput *> *monitors;
    NSDictionary *profile;
    NSMutableArray<NSDictionary *> *pendingRestores;
    NSTimer *timer;
    BOOL reading, paused;
    NSUInteger generation;
    NSInteger homeInput;
    NSTimeInterval lastGoodRead, learnUntil;
    NSString *lastStatus;
    InputFilter filter;
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    (void)notification;
    NSUserDefaults *prefs = NSUserDefaults.standardUserDefaults;
    NSDictionary *setup = LoadSetup(prefs);
    profile = setup[@"display"];
    homeInput = [setup[@"input"] integerValue];
    paused = [prefs boolForKey:@"Paused"];
    pendingRestores = [[prefs arrayForKey:@"PendingDisplays"] mutableCopy] ?: [NSMutableArray array];
    NSDictionary *legacy = [prefs dictionaryForKey:@"PendingRestore"];
    if (legacy) {
        if (![pendingRestores containsObject:legacy]) [pendingRestores addObject:legacy];
        [prefs setObject:pendingRestores forKey:@"PendingDisplays"];
        [prefs removeObjectForKey:@"PendingRestore"];
    }
    lastGoodRead = NSProcessInfo.processInfo.systemUptime;
    item = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
    item.button.image = [NSImage imageWithSystemSymbolName:@"display.2" accessibilityDescription:@"Shared Display Switcher"];
    item.button.image.template = YES;
    NSMenu *menu = [NSMenu new];
    menu.autoenablesItems = NO;
    stateLine = [menu addItemWithTitle:@"Looking for displays…" action:nil keyEquivalent:@""];
    stateLine.enabled = NO;
    [menu addItem:NSMenuItem.separatorItem];
    NSMenuItem *choose = [menu addItemWithTitle:@"Choose shared display" action:nil keyEquivalent:@""];
    displaysMenu = [NSMenu new];
    displaysMenu.autoenablesItems = NO;
    displaysMenu.delegate = self;
    choose.submenu = displaysMenu;
    learnItem = [menu addItemWithTitle:@"" action:@selector(learn:) keyEquivalent:@""];
    learnItem.target = self;
    pauseItem = [menu addItemWithTitle:@"" action:@selector(togglePause:) keyEquivalent:@""];
    pauseItem.target = self;
    [menu addItem:NSMenuItem.separatorItem];
    [menu addItemWithTitle:@"Quit Shared Display Switcher" action:@selector(terminate:) keyEquivalent:@"q"];
    item.menu = menu;
    [self updateControls];
    timer = [NSTimer timerWithTimeInterval:1 repeats:YES block:^(NSTimer *unused) {
        (void)unused;
        [self poll];
    }];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
    [self poll];
}

- (void)menuNeedsUpdate:(NSMenu *)menu {
    [menu removeAllItems];
    NSArray *profiles = [monitors valueForKey:@"profile"];
    NSCountedSet *names = [[NSCountedSet alloc] initWithArray:[monitors valueForKey:@"name"] ?: @[]];
    for (MonitorInput *monitor in monitors) {
        NSString *title = monitor.name;
        if ([names countForObject:title] > 1 && monitor.profile) {
            NSMutableArray *tags = [NSMutableArray array];
            if ([monitor.profile[@"serial"] length]) [tags addObject:monitor.profile[@"serial"]];
            if ([monitor.profile[@"unit"] unsignedIntValue]) [tags addObject:[monitor.profile[@"unit"] stringValue]];
            title = [NSString stringWithFormat:@"%@ (%@)", title, [tags componentsJoinedByString:@" / "]];
        }
        NSMenuItem *choice = [menu addItemWithTitle:title action:@selector(choose:) keyEquivalent:@""];
        choice.target = self;
        choice.representedObject = monitor.profile;
        choice.enabled = UniqueDisplay(monitor.profile, profiles) != NSNotFound && FindExternalDisplay(monitor.profile);
        choice.state = MatchesDisplay(profile, monitor.profile) ? NSControlStateValueOn : NSControlStateValueOff;
    }
    if (!menu.numberOfItems) {
        [menu addItemWithTitle:@"No external DDC displays found" action:nil keyEquivalent:@""].enabled = NO;
    }
}

- (void)updateControls {
    learnItem.title = ValidInput(homeInput) ?
        [NSString stringWithFormat:@"Learn this Mac’s input (currently %@)", InputName(homeInput)] : @"Learn this Mac’s input";
    learnItem.enabled = profile != nil;
    pauseItem.title = paused ? @"Resume automatic switching" : @"Pause and restore display";
}

- (void)saveSetup {
    [NSUserDefaults.standardUserDefaults setObject:@{@"display":profile, @"input":@(homeInput)} forKey:@"DisplaySetup"];
    [self updateControls];
}

- (void)choose:(NSMenuItem *)sender {
    NSDictionary *next = sender.representedObject;
    if (!next || MatchesDisplay(profile, next)) return;
    generation++;
    filter.previous = 0;
    learnUntil = 0;
    for (NSDictionary *owned in pendingRestores.copy) [self restore:owned];
    profile = next;
    homeInput = 0;
    [self saveSetup];
    [self status:@"Show this Mac on the display, then choose Learn this Mac’s input"];
    [self poll];
}

- (void)learn:(id)sender {
    (void)sender;
    if (!profile) return;
    generation++; // Discard reads started before the user asked to learn.
    filter.previous = 0;
    learnUntil = NSProcessInfo.processInfo.systemUptime + readGrace;
    [self status:@"Reading the input shown on the shared display…"];
    [self poll];
}

- (void)togglePause:(id)sender {
    (void)sender;
    paused = !paused;
    generation++;
    filter.previous = 0;
    learnUntil = 0;
    [NSUserDefaults.standardUserDefaults setBool:paused forKey:@"Paused"];
    [self updateControls];
    [self poll];
}

- (void)status:(NSString *)status {
    if ([lastStatus isEqualToString:status]) return;
    lastStatus = [status copy];
    stateLine.title = status;
    item.button.toolTip = status;
    os_log(OS_LOG_DEFAULT, "Shared Display Switcher: %{public}@", status);
    fprintf(stderr, "%s | %s\n", [[NSISO8601DateFormatter new] stringFromDate:NSDate.date].UTF8String, status.UTF8String);
}

- (void)forgetRestore:(NSDictionary *)owned {
    [pendingRestores removeObject:owned];
    [NSUserDefaults.standardUserDefaults setObject:pendingRestores forKey:@"PendingDisplays"];
}

- (BOOL)restore:(NSDictionary *)owned {
    if (!owned || ![pendingRestores containsObject:owned]) return YES;
    CGDirectDisplayID target = FindExternalDisplay(owned);
    if (!target) return NO; // Keep this identity pending across a dock unplug or replacement.
    if (!CGDisplayIsActive(target) && !SetDesktopEnabled(target, YES)) return NO;
    if (!CGDisplayIsActive(target)) return NO;
    [self forgetRestore:owned];
    return YES;
}

- (void)poll {
    NSTimeInterval now = NSProcessInfo.processInfo.systemUptime;
    for (NSDictionary *owned in pendingRestores.copy) {
        if (paused || ![profile isEqual:owned] || now - lastGoodRead >= readGrace) [self restore:owned];
    }
    if (learnUntil && now >= learnUntil) {
        learnUntil = 0;
        generation++;
        filter.previous = 0;
        [self status:@"Could not learn a stable input · try again with the Mac visible"];
    }
    if (paused && !learnUntil) [self status:pendingRestores.count ? @"Paused · waiting to restore display" : @"Paused"];
    if (reading) return;
    reading = YES;
    NSUInteger request = generation;
    NSDictionary *toRead = (paused && !learnUntil) ? nil : profile;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        @autoreleasepool {
            NSArray *scanned = [MonitorInput scanReading:toRead];
            dispatch_async(dispatch_get_main_queue(), ^{
                self->reading = NO;
                if (request != self->generation) return;
                self->monitors = scanned;
                if (!self->paused || self->learnUntil) [self applyScan];
            });
        }
    });
}

- (void)applyScan {
    if (!profile) { [self status:@"Choose a shared display"]; return; }
    NSUInteger index = UniqueDisplay(profile, [monitors valueForKey:@"profile"]);
    MonitorInput *sample = index != NSNotFound ? monitors[index] : nil;
    CGDirectDisplayID target = sample ? FindExternalDisplay(profile) : 0;
    NSInteger stable = StableInput(&filter, target ? sample.code : -1);
    if (!target || !ValidInput(sample.code)) {
        [self status:learnUntil ? @"Waiting for a readable input to learn" : @"Waiting for the selected display and its input"];
        return;
    }
    lastGoodRead = NSProcessInfo.processInfo.systemUptime;
    if (!stable) return;
    if (learnUntil) {
        homeInput = stable;
        learnUntil = 0;
        [self saveSetup];
        if (paused) { [self status:@"Paused"]; return; }
    }
    if (!ValidInput(homeInput)) {
        [self status:@"Show this Mac on the display, then choose Learn this Mac’s input"];
        return;
    }
    NSString *port = InputName(stable);
    if (stable == homeInput || !HasIndependentDesktop(target) || CGDisplayIsInMirrorSet(target)) {
        if (![self restore:profile]) { [self status:@"Waiting to restore display"]; return; }
        NSString *state = CGDisplayIsActive(target) ? @"on Mac desktop" : @"already inactive";
        [self status:[NSString stringWithFormat:@"%@ · display %@", port, state]];
        return;
    }
    if (CGDisplayIsActive(target)) {
        BOOL alreadyOwned = [pendingRestores containsObject:profile];
        if (!alreadyOwned) {
            [pendingRestores addObject:profile];
            [NSUserDefaults.standardUserDefaults setObject:pendingRestores forKey:@"PendingDisplays"];
        }
        if (!SetDesktopEnabled(target, NO)) {
            if (!alreadyOwned) [self forgetRestore:profile];
            [self status:@"Could not remove display · retrying"];
            return;
        }
    }
    [self status:[NSString stringWithFormat:@"%@ · display %@", port,
        CGDisplayIsActive(target) ? @"removal pending" : @"off Mac desktop"]];
}

- (void)applicationWillTerminate:(NSNotification *)notification {
    (void)notification;
    [timer invalidate];
    for (NSDictionary *owned in pendingRestores.copy) [self restore:owned];
}
@end

int main(void) {
    @autoreleasepool {
        NSApplication *app = [NSApplication sharedApplication];
        __attribute__((objc_precise_lifetime)) Switcher *delegate = [Switcher new];
        app.delegate = delegate;
        [app run];
    }
    return 0;
}
