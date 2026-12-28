#import "CombineView.h"
#import "MixView.h"
#include "Draw.h"
#include "../core/ModelTable.h"
#include <algorithm>

using namespace ui; using ft::Combined; using ft::UnitState;

enum Act { kUse, kClock, kSync, kMake, kRemove };
struct Spot { Act act; int index; NSRect r; };
struct Row { std::string uid; NSString* name; UnitInfo info; bool here, use; };       // here: connected now

static const CGFloat kRowH = 40;

@interface CombineView () <NSTextFieldDelegate>
@end

@implementation CombineView {
    ft::Link* _link; std::vector<Row> _rows; std::string _clock; bool _joined, _touched, _busy; Combined _made; std::vector<UnitState> _states; std::vector<double> _rates;
    NSTextField* _name; std::vector<Spot> _spots; Act _doneAct; NSString* _doneWord; bool _doneOk; NSUInteger _doneCount;
}

- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }

- (instancetype)initWithFrame:(NSRect)f {
    if (!(self = [super initWithFrame:f])) return nil;
    _name = [NSTextField new]; _name.placeholderString = @"Name"; _name.font = font(13); _name.bezeled = NO; _name.drawsBackground = NO; _name.textColor = rgb(kText); _name.focusRingType = NSFocusRingTypeNone;
    _name.stringValue = @(Combined().name.c_str()); _name.delegate = self; [self addSubview:_name]; return self;
}
- (void)useLink:(ft::Link*)link { _link = link; [self reload]; }
- (void)controlTextDidChange:(NSNotification*)n { _touched = true; _doneWord = nil; self.needsDisplay = YES; }

// ---- what is there

static NSString* modelName(const std::string& uid) {                       // a unit that is not connected: its UID still names the model
    size_t n = 0; const ft::Model* t = ft::modelTable(n); for (size_t i = 0; i < n; i++) if (uid.find(std::string(":") + t[i].id + ":") != std::string::npos) return @(t[i].name); return @(uid.c_str());
}

- (void)reload {
    if (!_link) return; std::vector<Row> rows; _made = ft::madeCombined(*_link);
    for (auto& u : _link->units()) {
        CFPropertyListRef p = _link->copy(u.id, ft::kInfoSel); Row r{u.uid, @(u.name.c_str()), readInfo(CFDictionaryRef(p)), true, true}; if (p) CFRelease(p);
        int same = 1; for (auto& o : rows) if ([o.name hasPrefix:r.name]) same++; if (same > 1) r.name = [NSString stringWithFormat:@"%@ (%d)", r.name, same];
        for (auto& o : _rows) if (o.uid == r.uid && _touched) r.use = o.use; if (r.info.usb1) r.use = false; rows.push_back(r);
    }
    for (auto& u : _made.units) { bool known = false; for (auto& r : rows) known = known || r.uid == u; if (!known) rows.push_back({u, modelName(u), UnitInfo(), false, false}); }
    if (!_touched && _made.exists()) {                                      // nothing chosen here yet: show what is made
        for (auto& r : rows) r.use = r.here && std::find(_made.units.begin(), _made.units.end(), r.uid) != _made.units.end();
        _clock = _made.units[0]; _joined = _made.joined; if (!_name.currentEditor) _name.stringValue = @(_made.name.c_str());
    }
    _rows = rows; [self keepClock]; [self readStates]; self.needsDisplay = YES;
}
- (void)keepClock { for (auto& r : _rows) if (r.use && r.uid == _clock) return; _clock.clear(); for (auto& r : _rows) if (r.use) { _clock = r.uid; return; } }

- (void)readStates {
    _states.clear(); for (size_t i = 0; i < _made.units.size(); i++) _states.push_back(ft::stateOf(*_link, _made, i));
    _rates.clear(); const auto units = _link->units(); for (auto& r : _rows) { double v = 0; for (auto& u : units) if (u.uid == r.uid) v = _link->rate(u.id); _rates.push_back(v); }
}
- (BOOL)fine { for (auto s : _states) if (s != UnitState::Fine) return NO; return _made.whole; }
- (BOOL)check {
    if (!_link || !_made.exists() || _busy) return [self fine]; const auto was = _states; const auto rates = _rates; [self readStates]; if (was != _states || rates != _rates) self.needsDisplay = YES; return [self fine];
}

- (Combined)chosen {
    Combined c; c.name = [_name.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet].UTF8String; c.joined = _joined;
    if (!_clock.empty()) c.units.push_back(_clock); for (auto& r : _rows) if (r.use && r.uid != _clock) c.units.push_back(r.uid); return c;
}
- (bool)canJoin { for (auto& r : _rows) if (r.use && r.uid != _clock && !r.info.spdifClock) return false; return true; }
- (bool)canMake { const Combined c = [self chosen]; return !_busy && c.units.size() > 1 && !c.name.empty() && (!c.joined || [self canJoin]) && !(c == _made); }

// ---- drawing

static NSString* word(UnitState s) {
    switch (s) { case UnitState::Fine: return @"Locked"; case UnitState::Gone: return @"Not connected"; case UnitState::Silent: return @"Not answering"; case UnitState::Searching: return @"Searching"; case UnitState::InternalClock: return @"Internal clock"; case UnitState::OtherRate: return @"Other rate"; }
    return @"";
}
static NSString* span(int from, int n) { return n < 1 ? @"–" : n == 1 ? [NSString stringWithFormat:@"%d", from] : [NSString stringWithFormat:@"%d–%d", from, from + n - 1]; }

- (NSRect)card { const NSSize b = self.bounds.size; return NSMakeRect(20, 20, b.width - 40, b.height - 30); }
- (CGFloat)columnWidth { return ([self card].size.width - 3 * 24) / 2; }
- (CGFloat)rightX { return [self card].origin.x + 24 + [self columnWidth] + 24; }
- (void)resizeSubviewsWithOldSize:(NSSize)old { [super resizeSubviewsWithOldSize:old]; _name.frame = NSMakeRect([self rightX] + 100, [self card].origin.y + 20 + 30 + 5, [self columnWidth] - 112, 18); }

- (void)button:(NSRect)r title:(NSString*)t act:(Act)act strong:(bool)strong enabled:(bool)on {
    if (_doneWord && _doneAct == act) { fill(r, _doneOk ? 0x00d95f : 0xc0392b, 6); text(_doneWord, r, font(12, NSFontWeightSemibold), _doneOk ? 0x06210f : 0xffffff); return; }
    fill(r, on && strong ? 0x2f6b3a : kControl, 6); stroke(r, on && strong ? 0x3f8a4c : kEdge, 6); text(t, r, font(12, NSFontWeightMedium), !on ? kEdge : strong ? 0xd8f5dc : kText);
    if (on) _spots.push_back({act, 0, r});
}

- (void)drawRect:(NSRect)dirty {
    fill(self.bounds, kGround); _spots.clear(); const NSRect c = [self card]; box(c, kPanel, kLine, 10);
    const CGFloat w = [self columnWidth], lx = c.origin.x + 24, rx = [self rightX], top = c.origin.y + 20;

    CGFloat y = top; section(@"Units", NSMakeRect(lx, y, w, 14)); y += 30;
    for (size_t i = 0; i < _rows.size(); i++, y += kRowH + 6) {
        const Row& r = _rows[i]; const NSRect line = NSMakeRect(lx, y, w, kRowH); const bool can = r.here && !r.info.usb1; fill(line, kStrip, 8); stroke(line, kLine, 8);
        const NSRect tick = NSMakeRect(lx + 12, y + 12, 16, 16); fill(tick, r.use ? kGreen : kWell, 4); stroke(tick, r.use ? kGreen : kEdge, 4); if (r.use) text(@"✓", tick, font(11, NSFontWeightBold), kWell);
        const NSRect clock = NSMakeRect(NSMaxX(line) - 66, y + 8, 56, 24); const bool isClock = r.use && r.uid == _clock;
        if (r.use) { fill(clock, isClock ? kGreen : kControl, 4); stroke(clock, isClock ? kGreen : kEdge, 4); text(@"CLOCK", clock, font(10, NSFontWeightSemibold), isClock ? kWell : kMuted); _spots.push_back({kClock, int(i), clock}); }
        CGFloat right = clock.origin.x - 10; const auto m = std::find(_made.units.begin(), _made.units.end(), r.uid);
        if (m != _made.units.end() && size_t(m - _made.units.begin()) < _states.size()) {
            const UnitState s = _states[size_t(m - _made.units.begin())]; NSString* t = word(s); const CGFloat tw = width(t, font(12)); right -= tw + 16;
            fill(NSMakeRect(right, y + 16, 8, 8), s == UnitState::Fine ? kGreen : kAmber, 4); text(t, NSMakeRect(right + 14, y, tw + 4, kRowH), font(12), s == UnitState::Fine ? kText : kAmber, 0);
        }
        text(r.name, NSMakeRect(lx + 40, y, std::max<CGFloat>(20, right - lx - 50), kRowH), font(13, NSFontWeightSemibold), can ? kText : kEdge, 0);
        if (can) _spots.push_back({kUse, int(i), line});                    // after its clock button, which wins the click
    }
    y += 14; section(@"Sync", NSMakeRect(lx, y, w, 14)); y += 30; CGFloat x = lx + 3; std::vector<NSRect> rs; NSArray* titles = @[@"macOS", @"S/PDIF cable"];
    for (NSString* t in titles) { const CGFloat tw = width(t, font(12, NSFontWeightSemibold)) + 28; rs.push_back(NSMakeRect(x, y, tw, 26)); x += tw; }
    box(NSInsetRect(NSUnionRect(rs[0], rs[1]), -3, -3), kWell, kLine, 8);
    for (int i = 0; i < 2; i++) { const bool on = !i || [self canJoin], sel = _joined == (i == 1); if (sel) fill(rs[size_t(i)], on ? kRaised : kControl, 6); text(titles[NSUInteger(i)], rs[size_t(i)], font(12, sel ? NSFontWeightSemibold : NSFontWeightRegular), !on ? kEdge : sel ? kText : kMuted); if (on) _spots.push_back({kSync, i, rs[size_t(i)]}); }

    y = top; section(@"Combined device", NSMakeRect(rx, y, w, 14)); y += 30;
    text(@"Name", NSMakeRect(rx, y, 90, 28), font(12), kMuted, 0); box(NSMakeRect(rx + 90, y, w - 90, 28), kWell, kEdge, 6); y += 40;
    const Combined want = [self chosen]; double rate = 0; for (size_t i = 0; i < _rows.size() && i < _rates.size(); i++) if (_rows[i].uid == _clock) rate = _rates[i];
    text(@"Sample rate", NSMakeRect(rx, y, 90, 26), font(12), kMuted, 0); text(rate > 0 ? [NSString stringWithFormat:@"%g kHz", rate / 1000] : @"–", NSMakeRect(rx + 90, y, 120, 26), digits(12), kText, 0); y += 36;
    text(@"Channels", NSMakeRect(rx, y, 90, 20), font(12), kMuted, 0); const CGFloat ix = rx + w - 150, ox = rx + w - 70; text(@"In", NSMakeRect(ix, y, 70, 20), font(11), kMuted, 0); text(@"Out", NSMakeRect(ox, y, 70, 20), font(11), kMuted, 0); y += 22;
    int in = 1, out = 1;
    for (auto& u : want.units) for (auto& r : _rows) if (r.uid == u) {
        text(r.name, NSMakeRect(rx + 90, y, ix - rx - 100, 24), font(12), kText, 0); text(span(in, r.info.streamIn), NSMakeRect(ix, y, 70, 24), digits(12), kText, 0); text(span(out, r.info.streamOut), NSMakeRect(ox, y, 70, 24), digits(12), kText, 0);
        in += r.info.streamIn; out += r.info.streamOut; y += 26;
    }
    y += 18; const bool there = _made.exists(), change = there && !(want == _made);
    [self button:NSMakeRect(rx + 90, y, 110, 30) title:_busy ? @"…" : there ? @"Update" : @"Create" act:kMake strong:true enabled:[self canMake]];
    [self button:NSMakeRect(rx + 210, y, 110, 30) title:@"Remove" act:kRemove strong:false enabled:there && !_busy]; y += 44;
    text(@"Status", NSMakeRect(rx, y, 90, 26), font(12), kMuted, 0); const bool good = there && [self fine], gone = std::find(_states.begin(), _states.end(), UnitState::Gone) != _states.end();
    fill(NSMakeRect(rx + 90, y + 9, 8, 8), !there ? kEdge : good ? kGreen : kAmber, 4);
    text(!there ? @"Not created" : !_made.whole ? @"Changed in macOS" : gone ? @"Unit not connected" : !good ? @"Not in sync" : change && _touched ? @"Active, changes not applied" : @"Active", NSMakeRect(rx + 106, y, w - 106, 26), font(12), !there ? kMuted : good ? kText : kAmber, 0);
}

// ---- clicks

- (void)run:(Act)act {
    if (_busy) return; _busy = true; self.needsDisplay = YES; const Combined c = [self chosen]; ft::Link* l = _link; __weak CombineView* me = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{                                  // macOS takes its time
        const bool ok = act == kMake ? ft::makeCombined(*l, c) : ft::removeCombined(*l);
        dispatch_async(dispatch_get_main_queue(), ^{
            CombineView* v = me; if (!v) return; v->_busy = false; if (ok) v->_touched = act == kRemove; [v reload]; if (v.onChange) v.onChange();
            v->_doneAct = act; v->_doneOk = ok; v->_doneWord = !ok ? @"Failed" : act == kMake ? @"Done" : @"Removed"; const NSUInteger mine = ++v->_doneCount;
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(1.2 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{ CombineView* u = me; if (u && u->_doneCount == mine) { u->_doneWord = nil; u.needsDisplay = YES; } });
        });
    });
}

- (void)mouseDown:(NSEvent*)ev {
    const NSPoint p = [self convertPoint:ev.locationInWindow fromView:nil]; [self.window makeFirstResponder:nil]; if (_busy) return;
    for (auto& s : _spots) {
        if (!NSPointInRect(p, s.r)) continue; const size_t i = size_t(s.index);
        switch (s.act) {
        case kUse: _rows[i].use = !_rows[i].use; _touched = true; [self keepClock]; break;
        case kClock: _clock = _rows[i].uid; _touched = true; break;
        case kSync: _joined = s.index == 1; _touched = true; break;
        case kMake: case kRemove: [self run:s.act]; return;
        }
        _doneWord = nil; self.needsDisplay = YES; return;                       // changed again while the button still said "Done": it must answer at once
    }
}

@end
