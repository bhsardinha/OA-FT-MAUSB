// The Combine view: several units as one macOS device (Combined.h does it): which units, which gives the clock, how the others follow, and how they are doing.
#import <AppKit/AppKit.h>
#include "Combined.h"
#include "Link.h"

@interface CombineView : NSView
- (void)useLink:(ft::Link*)link;
- (void)reload;                                          // the units or the combined device changed
- (BOOL)check;                                           // once a second while a combined device exists; NO: a unit in it is in trouble
@property (nonatomic, copy) void (^onChange)(void);      // the combined device was made or removed here
@end
