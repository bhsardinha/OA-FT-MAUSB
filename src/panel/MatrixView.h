// The Matrix view: every source into every output pair at once, one cell per level (plan v3 decision A1). It edits the same
// mix as the Mix view, through it: same undo, same links, same push to the driver.
#import <AppKit/AppKit.h>
#import "MixView.h"

@interface MatrixView : NSView
- (void)unitChanged;                                      // another unit, or none: a drag under way ends
- (void)mixChanged;                                       // from the Mix view's onChange
@property (nonatomic, weak) MixView* mix;
@end
