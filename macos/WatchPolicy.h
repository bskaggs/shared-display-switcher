#import <Foundation/Foundation.h>

typedef struct { NSInteger previous; } InputFilter;
BOOL ValidInput(NSInteger code);
NSInteger StableInput(InputFilter *filter, NSInteger code);
NSString *InputName(NSInteger code);
NSDictionary *DisplayProfile(NSString *serial, uint32_t vendor, uint32_t model, uint32_t unit);
BOOL MatchesDisplay(NSDictionary *enrolled, NSDictionary *candidate);
NSUInteger UniqueDisplay(NSDictionary *enrolled, NSArray<NSDictionary *> *candidates);
NSDictionary *LoadSetup(NSUserDefaults *prefs);
