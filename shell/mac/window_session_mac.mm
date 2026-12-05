#import "window_session_mac.h"

@implementation MoteDocumentSession

- (instancetype)init
{
    self = [super init];
    if (self)
        _lastText = @"";
    return self;
}

@end

@implementation MoteViewPreferences

- (instancetype)init
{
    self = [super init];
    if (self) {
        _followSystem = YES;
        _lastZoom = 1.0;
    }
    return self;
}

@end

@implementation MoteSaveContinuation

- (void)reset
{
    self.action = 0;
    self.path = nil;
    self.text = nil;
}

@end
