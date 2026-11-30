#import "MonitorInput.h"
#import "WatchPolicy.h"
#import "avservice.h"
#import "i2c.h"

static NSInteger readInput(AVServiceInfos *sink) {
    DDCTransport link = getAVServiceDDCTransport(sink);
    if (!link.service) return -1;
    DDCPacket request = createDDCPacket(INPUT);
    prepareDDCRead(&request);
    DDCPacket reply = {.inputAddr = request.inputAddr};
    NSInteger code = -1;
    if (performDDCWriteAtChipAddress(link.service, link.chipAddress, &request) == kIOReturnSuccess &&
        performDDCReadAtChipAddress(link.service, link.chipAddress, &reply) == kIOReturnSuccess &&
        checkDDCReply(reply.data, INPUT) == DDC_REPLY_OK) {
        code = (reply.data[8] << 8) | reply.data[9];
    }
    CFRelease(link.service);
    return code;
}

@implementation MonitorInput
+ (NSArray<MonitorInput *> *)scanReading:(NSDictionary *)profile {
    AVServiceInfos sinks[MAX_AVSERVICES];
    int count = getAVServiceInfos(sinks, MAX_AVSERVICES);
    NSMutableArray *monitors = [NSMutableArray array];
    NSMutableArray *profiles = [NSMutableArray array];
    int sinkIndex[MAX_AVSERVICES];
    for (int i = 0; i < count; i++) {
        AVServiceInfos *sink = &sinks[i];
        if (sink->edidStatus != kIOReturnSuccess) continue;
        MonitorInput *monitor = [[[self alloc] init] autorelease];
        monitor.name = sink->productName.length ? sink->productName : @"External display";
        monitor.profile = DisplayProfile(sink->alphNumSerial, sink->vendor, sink->model, sink->serial);
        monitor.code = -1;
        sinkIndex[monitors.count] = i;
        [monitors addObject:monitor];
        [profiles addObject:monitor.profile ?: @{}];
    }
    NSUInteger selected = UniqueDisplay(profile, profiles);
    if (selected != NSNotFound) {
        MonitorInput *monitor = monitors[selected];
        monitor.code = readInput(&sinks[sinkIndex[selected]]);
    }
    releaseAVServiceInfos(sinks, count);
    return monitors;
}

- (void)dealloc {
    [_name release];
    [_profile release];
    [super dealloc];
}
@end
