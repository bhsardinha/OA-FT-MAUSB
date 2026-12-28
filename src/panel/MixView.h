// The Mix view: one tab per output pair; input and Mac strips with meter, pan, solo, mute, fader and effect send; the master of the pair
// and its effect return; the effect below. Draws its still picture itself and only where the mix changed; the meters are MeterView's, and talks to the driver through Link.
#pragma once
#import <AppKit/AppKit.h>
#include "Link.h"
#include "../core/Mix.h"
#include <string>
#include <vector>

struct UnitInfo {
    std::string model, name; int inputs = 0, daw = 0, streamIn = 0, streamOut = 0, mixes = 0, firstDaw = 0, firstInput = 0, returnMixes = 0;
    double maxBoost = 0, firmware = 0, maxRate = 0; bool firmwareKnown = false, usb1 = false, spdifClock = true, plain = false;      // plain: no mixer in the unit
};
struct MeterState { std::vector<float> inputs, daw, outputs, fxReturn; bool locked = true, external = false, reachable = true; double rate = 0; int power = 0, inputsOff = 0, dawOff = 0, outputsOff = 0; };   // power: Unit::Power; …Off: channels the unit lost

UnitInfo readInfo(CFDictionaryRef);
MeterState readMeters(CFDictionaryRef);
bool readMix(CFDictionaryRef, ft::Mix&);                 // sizes the mix from the plist, then reads it

@interface MixView : NSView
- (void)showUnit:(uint32_t)unit info:(const UnitInfo&)info link:(ft::Link*)link;
- (void)reload;                                          // the mix changed in the driver (another panel, macOS volume, a scene)
- (BOOL)setMeters:(const MeterState&)m;                  // YES: something moved on screen
- (CGFloat)naturalWidth;                                 // the unit's strips at their natural width
- (NSSize)minimumSize;
- (void)lookChanged;                                     // ui::deskLook() was switched
@property (nonatomic, readonly) ft::Mix mix;
- (void)changeMix:(const ft::Mix&)mix undoName:(NSString*)name;   // every edit goes through here: undo, then the driver
- (void)registerUndoFrom:(const ft::Mix&)before name:(NSString*)name;   // after a drag made with undoName nil
@property (nonatomic, copy) void (^onChange)(void);      // the mix changed (an edit here or elsewhere, or the driver)
// Shared with the other views of the same mix (Matrix): the unit, its strips and their names, and pair links.
- (const UnitInfo&)info;
- (int)strips;
- (CGFloat)stripX:(int)i;
- (int)sourceOfStrip:(int)i;
- (BOOL)isDaw:(int)i;
- (BOOL)stripLost:(int)i;                              // bus power or a USB 1.1 port took it: drawn dim, takes no clicks
- (BOOL)pairLost:(int)p;
- (NSString*)pairName:(int)p;
- (NSString*)stripName:(int)i;
- (BOOL)isLinked:(int)i in:(const ft::Mix&)x;
- (void)follow:(int)i pair:(int)pair in:(ft::Mix&)x;      // a linked partner takes level, mute, solo and send
@end
