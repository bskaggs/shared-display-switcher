#import "WatchPolicy.h"

BOOL ValidInput(NSInteger code) {
    return code > 0 && code <= UINT16_MAX;
}

NSInteger StableInput(InputFilter *filter, NSInteger code) {
    NSInteger next = ValidInput(code) ? code : 0;
    NSInteger stable = next == filter->previous ? next : 0;
    filter->previous = next;
    return stable;
}

NSString *InputName(NSInteger code) {
    switch (code) {
        case 0x0f: return @"DisplayPort 1";
        case 0x10: return @"DisplayPort 2";
        case 0x11: return @"HDMI 1";
        case 0x12: return @"HDMI 2";
        default: return [NSString stringWithFormat:@"Input 0x%02lX", (unsigned long)code];
    }
}

NSDictionary *DisplayProfile(NSString *serial, uint32_t vendor, uint32_t model, uint32_t unit) {
    if (!vendor || !model || (!serial.length && !unit)) return nil;
    return @{@"serial":serial ?: @"", @"vendor":@(vendor), @"model":@(model), @"unit":@(unit)};
}

BOOL MatchesDisplay(NSDictionary *enrolled, NSDictionary *candidate) {
    if (![enrolled isKindOfClass:NSDictionary.class] || ![candidate isKindOfClass:NSDictionary.class]) return NO;
    if (![enrolled[@"vendor"] isEqual:candidate[@"vendor"]] ||
        ![enrolled[@"model"] isEqual:candidate[@"model"]]) return NO;
    NSString *serial = enrolled[@"serial"];
    uint32_t unit = [enrolled[@"unit"] unsignedIntValue];
    return (serial.length || unit) && (!serial.length || [serial isEqual:candidate[@"serial"]]) &&
           (!unit || [enrolled[@"unit"] isEqual:candidate[@"unit"]]);
}

NSUInteger UniqueDisplay(NSDictionary *enrolled, NSArray<NSDictionary *> *candidates) {
    NSUInteger found = NSNotFound;
    for (NSUInteger i = 0; i < candidates.count; i++) {
        if (!MatchesDisplay(enrolled, candidates[i])) continue;
        if (found != NSNotFound) return NSNotFound;
        found = i;
    }
    return found;
}

NSDictionary *LoadSetup(NSUserDefaults *prefs) {
    NSDictionary *setup = [prefs dictionaryForKey:@"DisplaySetup"];
    if (setup) return setup;
    NSDictionary *old = [prefs dictionaryForKey:@"SelectedG9Profile"];
    if (!old) return nil;
    // Version 1.0 used HDMI 2 when HomeInput had never been explicitly set.
    setup = @{@"display": old, @"input": [prefs integerForKey:@"HomeInput"] == 0x11 ? @0x11 : @0x12};
    [prefs setObject:setup forKey:@"DisplaySetup"];
    return setup;
}
