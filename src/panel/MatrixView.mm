#import "MatrixView.h"
#include "Draw.h"
#include "../core/ModelTable.h"
#include <algorithm>
#include <cmath>
#include <vector>

using namespace ui;

// A cell's level: a source in an output pair's mix, that pair's effect return, or that pair's master. Rows are the Mix view's
// strips in its order; columns are output pairs, so each cell is exactly one value of the mix (a source's pan stays as set).
enum Row { kSource, kReturnRow, kMasterRow };
enum Quick { kMacOnly, kTracking, kCopyFirst, kReset };
struct Cell { Row row; int strip, pair; NSRect r; };
struct Button { Quick q; NSRect r; };

static const CGFloat kAsideW = 240, kLabelW = 110, kTravel = 200, kBoostPx = 36;     // a drag's points for the cell's whole range

@implementation MatrixView {
    std::vector<Cell> _cells; std::vector<Button> _buttons;
    bool _dragging, _moved; Cell _drag; NSPoint _start; double _startValue; ft::Mix _before, _shown;   // _shown: the mix on screen
    double _carry; int _carryRow, _carryStrip, _carryPair;
}

- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }

- (double*)valueOf:(const Cell&)c in:(ft::Mix&)x {
    if (c.pair < 0 || c.pair >= int(x.mixes.size())) return nullptr; auto& o = x.mixes[size_t(c.pair)];
    switch (c.row) {
    case kSource: { const size_t s = size_t([_mix sourceOfStrip:c.strip]); return s < o.sources.size() ? &o.sources[s].level : nullptr; }
    case kReturnRow: return &o.returnLevel;
    case kMasterRow: return &o.level;
    }
    return nullptr;
}
- (double)topOf:(const Cell&)c { return c.row == kSource && [_mix isDaw:c.strip] ? _mix.info.maxBoost : 0; }

// ---- drawing: a still picture, drawn again only in the cells whose value changed

- (void)unitChanged { _dragging = _moved = false; _cells.clear(); _buttons.clear(); _shown = _mix.mix; self.needsDisplay = YES; }
- (void)mixChanged {
    ft::Mix a = _shown; const ft::Mix b = _mix.mix; ft::Mix now = b; _shown = b; if (self.hidden) return;   // drawn whole when it is shown again
    if (a.mixes.size() != b.mixes.size()) { self.needsDisplay = YES; return; }
    for (auto& c : _cells) {
        double *x = [self valueOf:c in:a], *y = [self valueOf:c in:now]; if (!x || !y) continue; bool same = *x == *y; *x = *y;
        if (c.row == kSource) { const size_t s = size_t([_mix sourceOfStrip:c.strip]); bool &m = a.mixes[size_t(c.pair)].sources[s].mute, n = b.mixes[size_t(c.pair)].sources[s].mute; same = same && m == n; m = n; }
        if (!same) [self setNeedsDisplayInRect:c.r];
    }
    if (!(a == b)) self.needsDisplay = YES;                                  // something other than a cell's value: links, names, monitoring
}

- (void)drawRect:(NSRect)dirty {
    fill(self.bounds, kGround); _cells.clear(); _buttons.clear();
    MixView* mv = _mix; if (!mv) return; const ft::Mix m = mv.mix; const UnitInfo& info = mv.info; if (m.mixes.empty()) return; _shown = m; ft::Mix x = m;         // x: valueOf wants one it could change
    auto wanted = [&](NSRect r) { return bool([self needsToDrawRect:r]); };
    const NSSize b = self.bounds.size;
    const NSRect card = NSMakeRect(20, 20, b.width - 40 - kAsideW - 12, b.height - 30), aside = NSMakeRect(NSMaxX(card) + 12, 20, kAsideW, 196);
    box(card, kPanel, kLine, 10);

    const int pairs = int(m.mixes.size()), n = [mv strips]; const bool returns = info.returnMixes > 0;
    const int rows = n + 1 + (returns ? 1 : 0), groups = 2 + (returns ? 1 : 0) + 1;              // inputs, Mac, effect, master
    const CGFloat gx = card.origin.x + 20, gw = card.size.width - 40, top = card.origin.y + 16;
    const CGFloat rowH = std::max<CGFloat>(20, std::min<CGFloat>(28, std::floor((card.size.height - 16 - 30 - groups * 28 - 16) / rows)));
    const CGFloat colW = std::min<CGFloat>(150, std::floor((gw - kLabelW) / pairs)), gridW = kLabelW + colW * pairs;
    const CGFloat x0 = gx + std::floor((gw - gridW) / 2);
    for (int p = 0; p < pairs; p++) if (wanted(NSMakeRect(x0 + kLabelW + colW * p, top, colW, 22))) text([mv pairName:p], NSMakeRect(x0 + kLabelW + colW * p, top, colW, 22), font(11, NSFontWeightSemibold), [mv pairLost:p] ? kEdge : kMuted);
    CGFloat y = top + 30;

    auto group = [&](NSString* t) { const NSRect r = NSMakeRect(x0, y + 4, gridW, 14); if (wanted(r)) section(t, r); y += 28; };
    auto row = [&](NSString* label, Row r, int strip, bool dim, bool linkedBelow) {
        if (wanted(NSMakeRect(x0, y, kLabelW, rowH))) text(label, NSMakeRect(x0, y, kLabelW - 10, rowH - 4), font(12, NSFontWeightMedium), dim ? kMuted : kText, 0);
        for (int p = 0; p < pairs; p++) {
            const Cell c{r, strip, p, NSMakeRect(x0 + kLabelW + colW * p + 2, y, colW - 4, rowH - 4)};
            if (r == kReturnRow && p >= info.returnMixes) continue;                       // pairs without an effect return show none
            double* v = [self valueOf:c in:x]; if (!v) continue;
            if ([mv pairLost:p] || (r == kSource && [mv stripLost:strip])) { fill(c.r, kControl, 5, 0.35); continue; }      // the unit has no such channel now
            _cells.push_back(c); if (!wanted(c.r)) continue;
            const double db = *v; const bool off = db <= -127;
            bool muted = false; if (r == kSource) muted = m.mixes[size_t(p)].sources[size_t([mv sourceOfStrip:strip])].mute;
            // a small horizontal fader: the fill runs from the left to the level on the faders' law, brighter as it rises; Mac
            // rows keep the last 15% for the boost above 0 dB, in amber, with a tick at 0 dB
            const double top = [self topOf:c]; const CGFloat boostW = top > 0 ? std::round(c.r.size.width * 0.15) : 0, zeroW = c.r.size.width - boostW;
            fill(c.r, kControl, 5);
            if (!off) {
                [NSGraphicsContext saveGraphicsState]; [[NSBezierPath bezierPathWithRoundedRect:c.r xRadius:5 yRadius:5] addClip];
                const CGFloat level = db > 0 ? zeroW + boostW * std::min(1.0, db / top) : zeroW * posOf(db);
                fill(NSMakeRect(c.r.origin.x, c.r.origin.y, std::min(level, zeroW), c.r.size.height), 0x2f6b3a, 0, std::max(0.35, posOf(db)));
                if (level > zeroW) fill(NSMakeRect(c.r.origin.x + zeroW, c.r.origin.y, level - zeroW, c.r.size.height), 0x6b5520);
                [NSGraphicsContext restoreGraphicsState];
            }
            if (top > 0) fill(NSMakeRect(c.r.origin.x + zeroW, c.r.origin.y + 3, 1, c.r.size.height - 6), kAmber, 0, 0.45);
            stroke(c.r, muted ? kMuteColour : kEdge, 5);
            text(off ? @"·" : dbText(db), c.r, digits(11), off ? kEdge : (muted || dim) ? kMuted : kText);
        }
        if (linkedBelow) fill(NSMakeRect(x0 + kLabelW - 6, y + rowH / 2, 2, rowH), kGreen, 1);       // a linked pair: a bar joins its rows
        y += rowH;
    };
    group(@"Inputs");
    for (int i = 0; i < info.inputs; i++) row([mv stripName:i], kSource, i, m.inputsOff || [mv stripLost:i], i % 2 == 0 && i + 1 < info.inputs && [mv isLinked:i in:m]);
    group(@"From the Mac");
    for (int i = info.inputs; i < n; i++) row([mv stripName:i], kSource, i, [mv stripLost:i], (i - info.inputs) % 2 == 0 && i + 1 < n && [mv isLinked:i in:m]);
    if (returns) { group(@"Effect"); row(@"Return", kReturnRow, -1, false, false); }
    group(@"Master"); row(@"Level", kMasterRow, -1, false, false);

    // quick setups
    const bool side = wanted(aside); if (side) { box(aside, kPanel, kLine, 10); section(@"Quick setups", NSMakeRect(aside.origin.x + 14, aside.origin.y + 12, aside.size.width - 28, 14)); }
    NSArray* names = @[@"Mac only", @"Tracking", [NSString stringWithFormat:@"Copy %@ to all", [mv pairName:0]], @"Reset"];
    for (int k = 0; k < 4; k++) {
        const NSRect r = NSMakeRect(aside.origin.x + 14, aside.origin.y + 38 + 38 * k, aside.size.width - 28, 30);
        if (side) { fill(r, kControl, 6); stroke(r, kEdge, 6); text(names[NSUInteger(k)], r, font(12, NSFontWeightMedium), kText); }
        _buttons.push_back({Quick(k), r});
    }
}

// ---- quick setups: each is one undoable change of the whole mix

- (const ft::Model*)model { size_t c = 0; const ft::Model* t = ft::modelTable(c); for (size_t i = 0; i < c; i++) if (_mix.info.model == t[i].id) return &t[i]; return nullptr; }

- (void)quick:(Quick)q {
    MixView* mv = _mix; ft::Mix x = mv.mix; const ft::Model* model = [self model]; if (!model) return;
    const ft::Mix d = ft::Mix::defaults(*model); NSString* name = @"Quick setup";
    auto keepNames = [&](ft::Mix& to) {
        for (size_t p = 0; p < to.mixes.size() && p < x.mixes.size(); p++) {
            to.mixes[p].name = x.mixes[p].name;
            for (size_t s = 0; s < to.mixes[p].sources.size() && s < x.mixes[p].sources.size(); s++) to.mixes[p].sources[s].name = x.mixes[p].sources[s].name;
        }
    };
    switch (q) {
    case kMacOnly: x.setup(*model, ft::Mix::Setup::MacOnly); name = @"Mac only"; break;
    case kTracking: x.setup(*model, ft::Mix::Setup::Tracking); name = @"Tracking"; break;
    case kCopyFirst:                                                          // the first pair's sources into every other mix
        for (size_t p = 1; p < x.mixes.size(); p++) for (size_t s = 0; s < x.mixes[p].sources.size(); s++) {
            auto& to = x.mixes[p].sources[s]; const auto& from = x.mixes[0].sources[s];
            to.level = from.level; to.pan = from.pan; to.mute = from.mute; to.solo = from.solo;
        }
        name = @"Copy mix"; break;
    case kReset: { ft::Mix r = d; keepNames(r); x = r; name = @"Reset"; break; }
    }
    [mv changeMix:x undoName:name];
}

// ---- mouse

- (const Cell*)cellAt:(NSPoint)p { for (auto& c : _cells) if (NSPointInRect(p, c.r)) return &c; return nullptr; }

- (void)set:(double)v cell:(const Cell&)c in:(ft::Mix&)x {
    double* p = [self valueOf:c in:x]; if (!p) return; *p = v;
    if (c.row == kSource) [_mix follow:c.strip pair:c.pair in:x];
}

- (void)mouseDown:(NSEvent*)ev {
    const NSPoint p = [self convertPoint:ev.locationInWindow fromView:nil];
    for (auto& b : _buttons) if (NSPointInRect(p, b.r)) { [self quick:b.q]; return; }
    const Cell* c = [self cellAt:p]; if (!c) return; ft::Mix x = _mix.mix; double* v = [self valueOf:*c in:x]; if (!v) return;
    if (ev.modifierFlags & NSEventModifierFlagOption) { [self set:0 cell:*c in:x]; [_mix changeMix:x undoName:@"Level"]; return; }
    if (ev.clickCount == 2) { [self set:(*v == 0 ? ft::Mix::kOff : 0) cell:*c in:x]; [_mix changeMix:x undoName:@"Level"]; return; }   // 0 dB <-> -inf
    _drag = *c; _dragging = true; _moved = false; _start = p; _startValue = *v; _before = x;
}

- (void)mouseDragged:(NSEvent*)ev {
    if (!_dragging) return; const NSPoint p = [self convertPoint:ev.locationInWindow fromView:nil];
    const double fine = (ev.modifierFlags & NSEventModifierFlagShift) ? 0.2 : 1; ft::Mix x = _mix.mix;
    [self set:dragDb(_startValue, (_start.y - p.y) * fine, kTravel, kBoostPx, [self topOf:_drag]) cell:_drag in:x];
    _moved = true; [_mix changeMix:x undoName:nil];
}

- (void)mouseUp:(NSEvent*)ev {
    if (!_dragging) return; _dragging = false; if (_moved) [_mix registerUndoFrom:_before name:@"Level"];
}

- (void)scrollWheel:(NSEvent*)ev {
    const NSPoint p = [self convertPoint:ev.locationInWindow fromView:nil]; const Cell* c = [self cellAt:p]; if (!c) return;
    const double d = (ev.isDirectionInvertedFromDevice ? -1 : 1) * ev.scrollingDeltaY * (ev.hasPreciseScrollingDeltas ? 0.05 : 0.5);
    if (int(c->row) != _carryRow || c->strip != _carryStrip || c->pair != _carryPair) { _carry = 0; _carryRow = int(c->row); _carryStrip = c->strip; _carryPair = c->pair; }
    _carry += d; const double steps = std::trunc(_carry); if (steps == 0) return; _carry -= steps;
    ft::Mix x = _mix.mix; double* v = [self valueOf:*c in:x]; if (!v) return;
    [self set:stepDb(*v, steps, [self topOf:*c]) cell:*c in:x]; [_mix changeMix:x undoName:@"Level"];
}

@end
