// The moving parts of the Mix view, and nothing else: meter bars, peak marks and peak numbers, as Core Animation layers over the static
// drawing. A bar is one ready-made gradient picture inside a clip; a level change only changes the clip's height, so the GPU does the work
// and no view is drawn again. Peak numbers are pictures too, made once per text and shared.
#pragma once
#import <AppKit/AppKit.h>
#include <vector>

struct MeterSlot { NSRect bar = NSZeroRect, label = NSZeroRect; bool across = false; };   // across: the bar runs left to right
                                                                    //   // in the superview's (flipped) coordinates; an empty rect: not shown

@interface MeterView : NSView
- (void)restyle;                                                    // the look changed: every picture is made again
- (void)place:(const std::vector<MeterSlot>&)slots;
- (BOOL)show:(size_t)i level:(double)f peak:(double)p text:(NSString*)t clipped:(BOOL)c;   // f, p: 0..1 of the bar, p < 0 none. YES: something on screen changed
@end

NSBitmapImageRep* picture(NSView*);                                 // a view as a picture, its meter layers included (snapshots, clickcheck)
