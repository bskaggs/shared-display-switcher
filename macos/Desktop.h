#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>

CGDirectDisplayID FindExternalDisplay(NSDictionary *profile);
BOOL HasIndependentDesktop(CGDirectDisplayID target);
BOOL SetDesktopEnabled(CGDirectDisplayID target, BOOL enabled);
