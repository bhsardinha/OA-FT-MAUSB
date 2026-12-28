// The Settings view: clock, latency, the unit's details and what happened since it was connected.
#import <AppKit/AppKit.h>
#include "MixView.h"
#include "Link.h"

@interface SettingsView : NSView
- (void)showUnit:(uint32_t)unit info:(const UnitInfo&)info link:(ft::Link*)link;
- (void)reload;                                          // rate, clock, margin and counters, from the driver
- (CGFloat)minimumHeight;                                // more for units with a front panel to set
- (BOOL)takeKey:(NSEvent*)e;                             // while a button step waits for its key; NO when none does
- (void)setMeters:(const MeterState&)m;                  // lock state
@end
