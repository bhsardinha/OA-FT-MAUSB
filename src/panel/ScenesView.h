// The Scenes view: named mixes kept by the driver (plan v3 decision A2: a list, plus export and import to a file).
#import <AppKit/AppKit.h>
#import "MixView.h"
#include "Link.h"

@interface ScenesView : NSView
@property (nonatomic, weak) MixView* mix;                 // recall is one undo step of the mix
- (void)showUnit:(uint32_t)unit info:(const UnitInfo&)info link:(ft::Link*)link;
- (void)reload;
@end
