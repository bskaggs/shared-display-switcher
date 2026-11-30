#import "../WatchPolicy.h"
#include <assert.h>

int main(void) {
    @autoreleasepool {
        InputFilter filter = {0};
        assert(!StableInput(&filter, 0x12));
        assert(StableInput(&filter, 0x12) == 0x12);
        assert(!StableInput(&filter, 0x0f));
        assert(!StableInput(&filter, 0x12)); // A one-sample menu transient.
        assert(!StableInput(&filter, 0x0f));
        assert(!StableInput(&filter, -1));
        assert(!StableInput(&filter, 0x0f)); // An error breaks the pair.
        assert(StableInput(&filter, 0x0f) == 0x0f);
        assert(!StableInput(&filter, 0x1234));
        assert(StableInput(&filter, 0x1234) == 0x1234);
        assert(!ValidInput(0) && !ValidInput(65536) && ValidInput(65535));
        assert([InputName(0x1234) isEqual:@"Input 0x1234"]);

        NSDictionary *a = DisplayProfile(@"fixture-A", 1, 2, 3);
        NSDictionary *b = DisplayProfile(@"fixture-B", 1, 2, 3);
        NSDictionary *numeric = DisplayProfile(nil, 1, 2, 3);
        assert(!DisplayProfile(nil, 1, 2, 0));
        assert(!MatchesDisplay(nil, a));
        assert(!MatchesDisplay(a, numeric)); // Never downgrade an enrolled identity.
        assert(!MatchesDisplay(a, DisplayProfile(@"fixture-A", 2, 2, 3)));
        assert(!MatchesDisplay(a, DisplayProfile(@"fixture-A", 1, 3, 3)));
        assert(!MatchesDisplay(a, DisplayProfile(@"fixture-A", 1, 2, 9)));
        assert(!MatchesDisplay(a, b));
        assert(MatchesDisplay(numeric, a));
        assert(MatchesDisplay(DisplayProfile(@"fixture-A", 1, 2, 0), a));
        NSArray *siblings = @[NSNull.null, a, b];
        assert(UniqueDisplay(b, siblings) == 2);
        assert(UniqueDisplay(numeric, siblings) == NSNotFound);
        assert(UniqueDisplay(numeric, @[numeric]) == 0);
        NSArray *duplicate = @[a, a];
        assert(UniqueDisplay(a, duplicate) == NSNotFound);
        assert(UniqueDisplay(nil, siblings) == NSNotFound);

        // An optional fixed display can occupy the docked display's old list position.
        NSDictionary *fixed = DisplayProfile(nil, 1, 2, 9);
        NSArray *both = @[fixed, numeric];
        assert(UniqueDisplay(numeric, @[fixed]) == NSNotFound);
        assert(UniqueDisplay(numeric, both) == 1);

        NSString *suite = [@"SwitcherTests." stringByAppendingString:NSUUID.UUID.UUIDString];
        NSUserDefaults *prefs = [[NSUserDefaults alloc] initWithSuiteName:suite];
        assert(!LoadSetup(prefs)); // Fresh installs require explicit pairing and learning.
        [prefs setObject:a forKey:@"SelectedG9Profile"];
        assert([LoadSetup(prefs)[@"input"] integerValue] == 0x12);
        [prefs removeObjectForKey:@"DisplaySetup"];
        [prefs setInteger:0x11 forKey:@"HomeInput"];
        assert([LoadSetup(prefs)[@"input"] integerValue] == 0x11);
        NSDictionary *newSetup = @{@"display":b, @"input":@0x1234};
        [prefs setObject:newSetup forKey:@"DisplaySetup"];
        assert([LoadSetup(prefs) isEqual:newSetup]);
        [prefs removePersistentDomainForName:suite];
        puts("WatchPolicy tests passed");
    }
    return 0;
}
