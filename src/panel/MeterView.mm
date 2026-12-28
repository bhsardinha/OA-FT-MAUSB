#import "MeterView.h"
#import <QuartzCore/QuartzCore.h>
#include "Draw.h"

using namespace ui;

static const CGFloat kLabelW = 52, kLabelH = 14;
static const double kGlide = 0.08;                                  // a bar slides to its new level until the next reading: the GPU fills in the frames

static CGImageRef image(CGFloat w, CGFloat h, CGFloat scale, void (^draw)(void)) CF_RETURNS_RETAINED;
static CGImageRef image(CGFloat w, CGFloat h, CGFloat scale, void (^draw)(void)) {
    CGColorSpaceRef s = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(nullptr, size_t(std::ceil(w * scale)), size_t(std::ceil(h * scale)), 8, 0, s, CGBitmapInfo(kCGImageAlphaPremultipliedFirst) | kCGBitmapByteOrder32Host);
    CGColorSpaceRelease(s); if (!c) return nullptr; CGContextScaleCTM(c, scale, scale);
    [NSGraphicsContext saveGraphicsState]; NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:c flipped:NO]; draw(); [NSGraphicsContext restoreGraphicsState];
    CGImageRef i = CGBitmapContextCreateImage(c); CGContextRelease(c); return i;
}

struct Meter { CALayer *clip, *light, *mark, *label; bool across = false; CGFloat h = 0, lit = -1, at = -1; NSString* text; };

@implementation MeterView { std::vector<MeterSlot> _slots; std::vector<Meter> _meters; NSCache* _texts; CGFloat _scale; NSSize _placed; }

- (instancetype)initWithFrame:(NSRect)f {
    if (!(self = [super initWithFrame:f])) return nil;
    self.layer = [CALayer layer]; self.wantsLayer = YES; _texts = [NSCache new]; _texts.countLimit = 300; _scale = 1; return self;
}
- (NSView*)hitTest:(NSPoint)p { return nil; }                       // clicks go to the Mix view
- (void)viewDidMoveToWindow { [super viewDidMoveToWindow]; [self rescale]; }
- (void)viewDidChangeBackingProperties { [super viewDidChangeBackingProperties]; [self rescale]; }
- (void)restyle { [_texts removeAllObjects]; _slots.clear(); _placed = NSZeroSize; [self place:{}]; }
- (void)rescale { const CGFloat s = self.window ? self.window.backingScaleFactor : 1; if (s == _scale) return; _scale = s; [_texts removeAllObjects]; auto keep = _slots; _slots.clear(); [self place:keep]; }

- (CALayer*)add:(CALayer*)to { CALayer* l = [CALayer layer]; NSNull* n = NSNull.null; l.actions = @{@"bounds": n, @"position": n, @"contents": n, @"hidden": n}; l.contentsScale = _scale; [to addSublayer:l]; return l; }

- (void)place:(const std::vector<MeterSlot>&)slots {
    const NSSize size = self.bounds.size; bool same = slots.size() == _slots.size() && NSEqualSizes(size, _placed);
    for (size_t i = 0; same && i < slots.size(); i++) same = NSEqualRects(slots[i].bar, _slots[i].bar) && NSEqualRects(slots[i].label, _slots[i].label) && slots[i].across == _slots[i].across;
    if (same) return; _slots = slots; _placed = size; self.layer.sublayers = nil; _meters.clear(); NSMutableDictionary* made = [NSMutableDictionary dictionary];
    for (auto& s : slots) {
        Meter m{}; m.lit = m.at = -1; const NSRect b = s.bar; m.across = s.across; m.h = s.across ? b.size.width : b.size.height;
        if (!NSIsEmptyRect(b)) {
            const CGFloat y = size.height - NSMaxY(b); id key = NSStringFromSize(b.size), light = made[key];
            if (!light) {
                light = CFBridgingRelease(image(b.size.width, b.size.height, _scale, ^{
                    NSRect r = NSMakeRect(0, 0, b.size.width, b.size.height); if (deskLook()) { if (s.across) desk::ledsAcross(r, true); else desk::leds(r, true, true); return; }
                    NSGradient* g = [[NSGradient alloc] initWithColorsAndLocations:rgb(kGreenDark), 0.0, rgb(kGreen), 0.7, rgb(kAmber), 0.88, rgb(kRed), 1.0, nil];
                    [g drawInBezierPath:[NSBezierPath bezierPathWithRoundedRect:r xRadius:2 yRadius:2] angle:90];
                })); made[key] = light;
            }
            m.clip = [self add:self.layer]; m.clip.masksToBounds = YES; m.clip.anchorPoint = CGPointZero; m.clip.position = CGPointMake(b.origin.x, y); m.clip.bounds = s.across ? CGRectMake(0, 0, 0, b.size.height) : CGRectMake(0, 0, b.size.width, 0);
            m.light = [self add:m.clip]; m.light.frame = CGRectMake(0, 0, b.size.width, b.size.height); m.light.contents = light;
            m.mark = [self add:self.layer]; m.mark.anchorPoint = CGPointZero; m.mark.bounds = CGRectMake(0, 0, b.size.width, 2); m.mark.position = CGPointMake(b.origin.x, y); m.mark.backgroundColor = rgb(kText).CGColor; m.mark.hidden = YES;
        }
        if (!NSIsEmptyRect(s.label)) { m.label = [self add:self.layer]; m.label.frame = CGRectMake(std::round(NSMidX(s.label) - kLabelW / 2), size.height - NSMaxY(s.label), kLabelW, kLabelH); }
        _meters.push_back(m);
    }
}

- (BOOL)show:(size_t)i level:(double)f peak:(double)p text:(NSString*)t clipped:(BOOL)c {
    if (i >= _meters.size()) return NO; Meter& m = _meters[i]; BOOL moved = NO;
    if (m.clip) {                                                    // whole pixels: a change too small to see costs nothing
        const CGFloat lit = std::round(m.h * f * _scale) / _scale, at = p < 0 ? -1 : std::round(m.h * p * _scale) / _scale;
        if (lit != m.lit) {
            if (m.lit >= 0 && self.window) { CABasicAnimation* a = [CABasicAnimation animationWithKeyPath:m.across ? @"bounds.size.width" : @"bounds.size.height"]; const CGSize now = (m.clip.presentationLayer ?: m.clip).bounds.size; a.fromValue = @(m.across ? now.width : now.height); a.toValue = @(lit); a.duration = kGlide; [m.clip addAnimation:a forKey:@"glide"]; }
            m.lit = lit; m.clip.bounds = m.across ? CGRectMake(0, 0, lit, m.clip.bounds.size.height) : CGRectMake(0, 0, m.clip.bounds.size.width, lit); moved = YES; }
        if (at != m.at) { m.at = at; m.mark.hidden = at < 0; if (at >= 0) m.mark.position = CGPointMake(m.mark.position.x, m.clip.position.y + std::min(at, m.h - 1) - 1); moved = YES; }
    }
    if (m.label && t && ![t isEqualToString:m.text]) {
        m.text = t; NSString* key = c ? [@"!" stringByAppendingString:t] : t; id pic = [_texts objectForKey:key];
        if (!pic) { pic = CFBridgingRelease(image(kLabelW, kLabelH, _scale, ^{ text(t, NSMakeRect(0, 0, kLabelW, kLabelH), digits(10, c ? NSFontWeightBold : NSFontWeightRegular), c ? kRed : kMuted); })); if (pic) [_texts setObject:pic forKey:key]; }
        m.label.contents = pic; moved = YES;
    }
    return moved;
}
@end

static void overlay(NSView* v, NSView* root, CGContextRef c) {
    if (v.hidden) return;
    if ([v isKindOfClass:MeterView.class]) { const NSRect r = [v convertRect:v.bounds toView:root]; CGContextSaveGState(c); CGContextTranslateCTM(c, r.origin.x, root.flipped ? root.bounds.size.height - NSMaxY(r) : r.origin.y); [v.layer renderInContext:c]; CGContextRestoreGState(c); }
    for (NSView* s in v.subviews) overlay(s, root, c);
}
NSBitmapImageRep* picture(NSView* v) {
    NSBitmapImageRep* rep = [v bitmapImageRepForCachingDisplayInRect:v.bounds]; [v cacheDisplayInRect:v.bounds toBitmapImageRep:rep];
    NSGraphicsContext* g = [NSGraphicsContext graphicsContextWithBitmapImageRep:rep]; overlay(v, v, g.CGContext); [g flushGraphics]; return rep;
}
