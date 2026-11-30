#import <Foundation/Foundation.h>

@interface MonitorInput : NSObject
@property (nonatomic, copy) NSDictionary *profile;
@property (nonatomic, copy) NSString *name;
@property (nonatomic) NSInteger code;
// Enumerate external DDC sinks, including ones currently off the Mac desktop.
// Only issue an input-source request for the unique enrolled display.
+ (NSArray<MonitorInput *> *)scanReading:(NSDictionary *)profile;
@end
