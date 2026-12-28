#import "ScenesView.h"
#include "Draw.h"
#include "../core/ModelTable.h"
#include <utility>
#include <vector>

using namespace ui;

// The driver keeps the scenes ('ftSC': names, and save / recall / rename / delete / import; 'ftSX': every scene whole, for
// export). They live with the unit's other state, so they come back with the unit on any account, panel open or not.
enum Act { kSave, kRecall, kRename, kDelete, kExport, kImport, kFactory };
struct Hit { Act act; NSInteger row; NSRect r; };

static const CGFloat kAsideW = 240, kRowH = 44;
static NSString* const kFormat = @"OpenAudio FT MAUSB scenes";

@interface ScenesView () <NSTextFieldDelegate>
@end

@implementation ScenesView {
    ft::Link* _link; uint32_t _unit; UnitInfo _info; NSArray<NSString*>* _names; std::vector<Hit> _hits;
    NSTextField* _newName; NSTextField* _editor; NSInteger _editing;
    Hit _down; NSString* _downName; bool _pressed, _inside;                        // the button held down; it acts when let go inside
    Act _doneAct; NSString* _doneName, * _doneWord; bool _doneOk; NSUInteger _doneCount;   // the button showing its result for a moment
}

- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }

- (instancetype)initWithFrame:(NSRect)f {
    if (!(self = [super initWithFrame:f])) return nil;
    _newName = [NSTextField new]; _newName.placeholderString = @"Name"; _newName.font = font(13); _newName.bezeled = NO; _newName.drawsBackground = NO;
    _newName.textColor = rgb(kText); _newName.focusRingType = NSFocusRingTypeNone; _newName.target = self; _newName.action = @selector(saveTyped:);
    [self addSubview:_newName]; _editing = -1; return self;
}

- (void)showUnit:(uint32_t)unit info:(const UnitInfo&)info link:(ft::Link*)link { _link = link; _unit = unit; _info = info; _pressed = false; _downName = nil; _doneWord = nil; _hits.clear(); [self endRename]; [self reload]; }

- (void)reload {
    NSMutableArray* names = [NSMutableArray array];
    if (_link && _unit) if (CFPropertyListRef p = _link->copy(_unit, ft::kScenesSel)) {
        if (CFGetTypeID(p) == CFArrayGetTypeID()) for (CFIndex i = 0; i < CFArrayGetCount(CFArrayRef(p)); i++) {
            CFTypeRef v = CFArrayGetValueAtIndex(CFArrayRef(p), i); if (CFGetTypeID(v) == CFStringGetTypeID()) [names addObject:(__bridge NSString*)v];
        }
        CFRelease(p);
    }
    NSArray* sorted = [names sortedArrayUsingSelector:@selector(localizedStandardCompare:)]; if (![sorted isEqual:_names]) { _names = sorted; self.needsDisplay = YES; }
}

- (NSRect)card { const NSSize b = self.bounds.size; return NSMakeRect(20, 20, b.width - 40 - kAsideW - 12, b.height - 30); }
- (NSRect)aside { const NSRect c = [self card]; return NSMakeRect(NSMaxX(c) + 12, 20, kAsideW, 158); }
- (NSRect)saveButton { const NSRect c = [self card]; return NSMakeRect(NSMaxX(c) - 20 - 90, c.origin.y + 40, 90, 28); }
- (NSRect)rowRect:(NSInteger)i { const NSRect c = [self card]; return NSMakeRect(c.origin.x + 20, c.origin.y + 84 + i * (kRowH + 6), c.size.width - 40, kRowH); }

- (void)resizeSubviewsWithOldSize:(NSSize)old {
    [super resizeSubviewsWithOldSize:old]; const NSRect c = [self card], s = [self saveButton];
    _newName.frame = NSMakeRect(c.origin.x + 30, s.origin.y + 5, s.origin.x - 10 - c.origin.x - 40, 18);
    if (_editor && _editing >= 0) { NSRect r = [self rowRect:_editing]; _editor.frame = NSMakeRect(r.origin.x + 12, r.origin.y + 10, 260, 24); }
}

// ---- drawing

- (void)drawRect:(NSRect)dirty {
    fill(self.bounds, kGround); _hits.clear(); if (!_unit) return;
    const NSRect c = [self card], a = [self aside];
    box(c, kPanel, kLine, 10); section(@"Scenes", NSMakeRect(c.origin.x + 20, c.origin.y + 14, c.size.width - 40, 14));
    auto button = [&](NSRect r, NSString* t, Act act, NSInteger row, bool strong) {
        NSString* name = row >= 0 ? _names[NSUInteger(row)] : nil;
        const bool held = _pressed && _inside && _down.act == act && (_downName == name || [_downName isEqual:name]);
        const bool done = _doneWord && _doneAct == act && (_doneName == name || [_doneName isEqual:name]);
        if (held) { fill(r, strong ? 0x1d4526 : kWell, 6); stroke(r, 0x3f8a4c, 6); text(t, NSOffsetRect(r, 0, 1), font(12, NSFontWeightMedium), strong ? 0xa9cfb0 : kText); }
        else if (done) { fill(r, _doneOk ? 0x00d95f : 0xc0392b, 6); text(_doneWord, r, font(12, NSFontWeightSemibold), _doneOk ? 0x06210f : 0xffffff); }
        else { fill(r, strong ? 0x2f6b3a : kControl, 6); stroke(r, strong ? 0x3f8a4c : kEdge, 6); text(t, r, font(12, NSFontWeightMedium), strong ? 0xd8f5dc : kText); }
        _hits.push_back({act, row, r});
    };
    const NSRect s = [self saveButton]; box(NSMakeRect(c.origin.x + 20, s.origin.y, s.origin.x - 10 - c.origin.x - 20, s.size.height), kWell, kEdge, 6);   // the name field's well
    button(s, @"Save", kSave, -1, true);
    for (NSInteger i = 0; i < NSInteger(_names.count); i++) {
        const NSRect r = [self rowRect:i]; if (NSMaxY(r) > NSMaxY(c) - 12) break;
        fill(r, kStrip, 8); stroke(r, kLine, 8);
        if (i != _editing) text(_names[NSUInteger(i)], NSMakeRect(r.origin.x + 14, r.origin.y, r.size.width - 330, kRowH), font(13, NSFontWeightSemibold), kText, 0);
        CGFloat x = NSMaxX(r) - 10;
        for (auto [t, act] : {std::pair<NSString*, Act>{@"Delete", kDelete}, {@"Rename", kRename}, {@"Recall", kRecall}}) {
            const CGFloat w = act == kRecall ? 90 : 80; x -= w; button(NSMakeRect(x, r.origin.y + 8, w, 28), t, act, i, false); x -= 8;
        }
    }
    box(a, kPanel, kLine, 10); section(@"Files", NSMakeRect(a.origin.x + 14, a.origin.y + 12, a.size.width - 28, 14));
    button(NSMakeRect(a.origin.x + 14, a.origin.y + 38, a.size.width - 28, 30), @"Export…", kExport, -1, false);
    button(NSMakeRect(a.origin.x + 14, a.origin.y + 76, a.size.width - 28, 30), @"Import…", kImport, -1, false);
    button(NSMakeRect(a.origin.x + 14, a.origin.y + 114, a.size.width - 28, 30), @"Factory scenes", kFactory, -1, false);
}

// The button says how it went, then goes back to its label.
- (void)show:(bool)ok word:(NSString*)word on:(Act)act name:(NSString*)name {
    _doneAct = act; _doneName = [name copy]; _doneWord = ok ? word : @"Failed"; _doneOk = ok; self.needsDisplay = YES;
    const NSUInteger mine = ++_doneCount; __weak ScenesView* me = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(1.2 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{ ScenesView* v = me; if (v && v->_doneCount == mine) { v->_doneWord = nil; v.needsDisplay = YES; } });
}

// ---- the driver

- (bool)command:(NSString*)key name:(NSString*)name extra:(NSDictionary*)extra {
    NSMutableDictionary* d = [NSMutableDictionary dictionaryWithObject:name forKey:key]; if (extra) [d addEntriesFromDictionary:extra];
    const bool ok = _link && _link->set(_unit, ft::kScenesSel, (__bridge CFDictionaryRef)d); [self reload]; return ok;
}

- (bool)ask:(NSString*)question yes:(NSString*)yes {                        // yes only if the unit asked about is still the one shown
    const uint32_t unit = _unit;
    NSAlert* a = [NSAlert new]; a.messageText = question; [a addButtonWithTitle:yes]; [a addButtonWithTitle:@"Cancel"];
    return [a runModal] == NSAlertFirstButtonReturn && unit && unit == _unit;
}
- (void)tell:(NSString*)what { NSAlert* a = [NSAlert new]; a.messageText = what; [a addButtonWithTitle:@"OK"]; [a runModal]; }

- (void)save:(NSString*)name {
    name = [name stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet]; if (!name.length) return;
    if ([_names containsObject:name] && ![self ask:[NSString stringWithFormat:@"Replace scene “%@”?", name] yes:@"Replace"]) return;
    const bool ok = [self command:@"save" name:name extra:nil]; if (ok) _newName.stringValue = @""; [self show:ok word:@"Saved" on:kSave name:nil];
}
- (void)saveTyped:(NSTextField*)f { [self save:f.stringValue]; }

- (void)recall:(NSString*)name {
    MixView* mv = _mix; const ft::Mix before = mv ? mv.mix : ft::Mix();
    const bool ok = [self command:@"recall" name:name extra:nil]; if (ok && mv) { [mv registerUndoFrom:before name:@"Recall Scene"]; [mv reload]; }
    [self show:ok word:@"Recalled" on:kRecall name:name];
}

- (void)beginRename:(NSInteger)i {
    [self endRename]; _editing = i; _editor = [NSTextField new]; _editor.font = font(13, NSFontWeightSemibold); _editor.stringValue = _names[NSUInteger(i)];
    _editor.delegate = self; _editor.target = self; _editor.action = @selector(renameTyped:); [self addSubview:_editor];
    [self resizeSubviewsWithOldSize:self.bounds.size]; [self.window makeFirstResponder:_editor]; self.needsDisplay = YES;
}
- (void)renameTyped:(NSTextField*)f {
    if (_editing < 0 || _editing >= NSInteger(_names.count)) { [self endRename]; return; }
    NSString* from = _names[NSUInteger(_editing)], * to = [f.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
    [self endRename];
    if (!to.length || [to isEqual:from]) return;
    if ([_names containsObject:to]) { [self tell:[NSString stringWithFormat:@"A scene named “%@” exists.", to]]; return; }
    [self command:@"rename" name:from extra:@{@"to": to}];
}
- (BOOL)control:(NSControl*)c textView:(NSTextView*)t doCommandBySelector:(SEL)s {        // Escape ends a rename unchanged
    if (c == _editor && s == @selector(cancelOperation:)) { [self endRename]; return YES; } return NO;
}
- (void)endRename { [_editor removeFromSuperview]; _editor = nil; _editing = -1; self.needsDisplay = YES; }

// ---- files: {format, version, model, scenes: {name: mix}}

- (NSString*)modelName { size_t n = 0; const ft::Model* t = ft::modelTable(n); for (size_t i = 0; i < n; i++) if (_info.model == t[i].id) return @(t[i].name); return @(_info.model.c_str()); }

- (void)exportScenes {
    CFPropertyListRef all = _link ? _link->copy(_unit, ft::kSceneDataSel) : nullptr; if (!all) return;
    NSDictionary* file = @{@"format": kFormat, @"version": @1, @"model": @(_info.model.c_str()), @"scenes": (__bridge NSDictionary*)all};
    NSSavePanel* p = [NSSavePanel savePanel]; p.nameFieldStringValue = [NSString stringWithFormat:@"%@ scenes.plist", [self modelName]];
    if ([p runModal] == NSModalResponseOK) {
        NSData* d = [NSPropertyListSerialization dataWithPropertyList:file format:NSPropertyListXMLFormat_v1_0 options:0 error:nil];
        if (!d || ![d writeToURL:p.URL atomically:YES]) [self tell:@"The file could not be written."]; else [self show:true word:@"Exported" on:kExport name:nil];
    }
    CFRelease(all);
}

- (void)importScenes {
    NSOpenPanel* p = [NSOpenPanel openPanel]; p.allowedFileTypes = @[@"plist"]; const uint32_t unit = _unit; if ([p runModal] != NSModalResponseOK || !unit || unit != _unit) return;
    NSData* d = [NSData dataWithContentsOfURL:p.URL]; id file = d ? [NSPropertyListSerialization propertyListWithData:d options:0 format:nil error:nil] : nil;
    if (![file isKindOfClass:NSDictionary.class] || ![file[@"format"] isEqual:kFormat] || ![file[@"scenes"] isKindOfClass:NSDictionary.class]) { [self tell:@"This is not a scenes file."]; return; }
    if (![file[@"model"] isEqual:@(_info.model.c_str())]) {
        size_t n = 0; const ft::Model* t = ft::modelTable(n); NSString* m = file[@"model"];
        for (size_t i = 0; i < n; i++) if ([m isEqual:@(t[i].id)]) m = @(t[i].name);
        [self tell:[NSString stringWithFormat:@"These scenes are for a %@.", m]]; return;
    }
    NSDictionary* scenes = file[@"scenes"]; NSMutableArray* clash = [NSMutableArray array]; for (NSString* k in scenes) if ([_names containsObject:k]) [clash addObject:k];
    if (clash.count && ![self ask:[NSString stringWithFormat:@"Replace %lu scene%@ with the same name?", (unsigned long)clash.count, clash.count == 1 ? @"" : @"s"] yes:@"Replace"]) return;
    NSMutableDictionary* cmd = [NSMutableDictionary dictionaryWithObject:scenes forKey:@"import"];
    if (!(_link && _link->set(_unit, ft::kScenesSel, (__bridge CFDictionaryRef)cmd))) [self tell:@"The scenes could not be imported."]; else [self show:true word:@"Imported" on:kImport name:nil];
    [self reload];
}

// ---- clicks

- (void)mouseDown:(NSEvent*)ev {
    const NSPoint p = [self convertPoint:ev.locationInWindow fromView:nil];
    for (auto& h : _hits) if (NSPointInRect(p, h.r)) {
        _down = h; _downName = h.row >= 0 && h.row < NSInteger(_names.count) ? _names[NSUInteger(h.row)] : nil; _pressed = _inside = true; self.needsDisplay = YES; return;
    }
    for (NSInteger i = 0; i < NSInteger(_names.count); i++) if (NSPointInRect(p, [self rowRect:i]) && ev.clickCount == 2) { [self recall:_names[NSUInteger(i)]]; return; }   // double-click a row: recall
}
- (void)mouseDragged:(NSEvent*)ev {
    if (!_pressed) return; const bool in = NSPointInRect([self convertPoint:ev.locationInWindow fromView:nil], _down.r); if (in != _inside) { _inside = in; self.needsDisplay = YES; }
}
- (void)mouseUp:(NSEvent*)ev {
    if (!_pressed) return; const bool in = NSPointInRect([self convertPoint:ev.locationInWindow fromView:nil], _down.r); NSString* name = _downName;
    _pressed = false; _downName = nil; self.needsDisplay = YES; if (!in) return;
    const NSInteger row = name ? NSInteger([_names indexOfObject:name]) : -1; if (_down.row >= 0 && (!name || row == NSNotFound)) return;   // the list changed meanwhile
    switch (_down.act) {
    case kSave: if ([_newName.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet].length) [self save:_newName.stringValue]; else [self.window makeFirstResponder:_newName]; break;
    case kRecall: [self recall:name]; break;
    case kRename: [self beginRename:row]; break;
    case kDelete: if ([self ask:[NSString stringWithFormat:@"Delete scene “%@”?", name] yes:@"Delete"]) if (![self command:@"delete" name:name extra:nil]) [self show:false word:nil on:kDelete name:name]; break;
    case kExport: [self exportScenes]; break;
    case kImport: [self importScenes]; break;
    case kFactory: if ([self ask:@"Restore the factory scenes?" yes:@"Restore"]) { const bool ok = _link && _link->set(_unit, ft::kScenesSel, (__bridge CFDictionaryRef)@{@"factory": @YES}); [self reload]; [self show:ok word:@"Restored" on:kFactory name:nil]; } break;
    }
}

@end
