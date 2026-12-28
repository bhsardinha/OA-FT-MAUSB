// The About view: what is installed, in which version, the units connected and the models supported. A still page; works with no unit.
#import <AppKit/AppKit.h>
#include "Link.h"

@interface AboutView : NSView
- (void)useLink:(ft::Link*)link;
- (void)reload;                                          // when shown, and when units come or go
@end
