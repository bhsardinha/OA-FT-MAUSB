// USB keyboard codes for the C-series buttons: from a key press on the Mac, and back to a name as the user's own keyboard layout prints it.
// A USB code names a key's place on the keyboard, not its letter, so the letter comes from the current layout.
#pragma once
#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>
#include "../core/FrontPanel.h"

namespace ui {

struct KeyRow { uint8_t mac, usb; const char* name; };      // name null: printed by the layout
inline const KeyRow kKeys[] = {
    {0, 0x04, 0}, {11, 0x05, 0}, {8, 0x06, 0}, {2, 0x07, 0}, {14, 0x08, 0}, {3, 0x09, 0}, {5, 0x0a, 0}, {4, 0x0b, 0}, {34, 0x0c, 0}, {38, 0x0d, 0}, {40, 0x0e, 0}, {37, 0x0f, 0}, {46, 0x10, 0},
    {45, 0x11, 0}, {31, 0x12, 0}, {35, 0x13, 0}, {12, 0x14, 0}, {15, 0x15, 0}, {1, 0x16, 0}, {17, 0x17, 0}, {32, 0x18, 0}, {9, 0x19, 0}, {13, 0x1a, 0}, {7, 0x1b, 0}, {16, 0x1c, 0}, {6, 0x1d, 0},
    {18, 0x1e, 0}, {19, 0x1f, 0}, {20, 0x20, 0}, {21, 0x21, 0}, {23, 0x22, 0}, {22, 0x23, 0}, {26, 0x24, 0}, {28, 0x25, 0}, {25, 0x26, 0}, {29, 0x27, 0},
    {36, 0x28, "Return"}, {53, 0x29, "Esc"}, {51, 0x2a, "Delete"}, {48, 0x2b, "Tab"}, {49, 0x2c, "Space"}, {27, 0x2d, 0}, {24, 0x2e, 0}, {33, 0x2f, 0}, {30, 0x30, 0}, {42, 0x31, 0},
    {41, 0x33, 0}, {39, 0x34, 0}, {50, 0x35, 0}, {43, 0x36, 0}, {47, 0x37, 0}, {44, 0x38, 0}, {10, 0x64, 0},
    {122, 0x3a, "F1"}, {120, 0x3b, "F2"}, {99, 0x3c, "F3"}, {118, 0x3d, "F4"}, {96, 0x3e, "F5"}, {97, 0x3f, "F6"}, {98, 0x40, "F7"}, {100, 0x41, "F8"}, {101, 0x42, "F9"}, {109, 0x43, "F10"},
    {103, 0x44, "F11"}, {111, 0x45, "F12"}, {105, 0x68, "F13"}, {107, 0x69, "F14"}, {113, 0x6a, "F15"}, {106, 0x6b, "F16"}, {64, 0x6c, "F17"}, {79, 0x6d, "F18"}, {80, 0x6e, "F19"},
    {115, 0x4a, "Home"}, {116, 0x4b, "Page Up"}, {117, 0x4c, "Fwd Del"}, {119, 0x4d, "End"}, {121, 0x4e, "Page Dn"}, {124, 0x4f, "→"}, {123, 0x50, "←"}, {125, 0x51, "↓"}, {126, 0x52, "↑"},
    {71, 0x53, "Clear"}, {75, 0x54, "Num /"}, {67, 0x55, "Num *"}, {78, 0x56, "Num −"}, {69, 0x57, "Num +"}, {76, 0x58, "Enter"}, {83, 0x59, "Num 1"}, {84, 0x5a, "Num 2"}, {85, 0x5b, "Num 3"},
    {86, 0x5c, "Num 4"}, {87, 0x5d, "Num 5"}, {88, 0x5e, "Num 6"}, {89, 0x5f, "Num 7"}, {91, 0x60, "Num 8"}, {92, 0x61, "Num 9"}, {82, 0x62, "Num 0"}, {65, 0x63, "Num ."}, {81, 0x67, "Num ="},
};

inline ft::FrontPanel::Key keyFrom(NSEvent* e) {                                             // code 0: a key a USB keyboard table cannot hold
    const NSEventModifierFlags f = e.modifierFlags; using P = ft::FrontPanel;
    const int m = (f & NSEventModifierFlagControl ? P::kControl : 0) | (f & NSEventModifierFlagShift ? P::kShift : 0) | (f & NSEventModifierFlagOption ? P::kOption : 0) | (f & NSEventModifierFlagCommand ? P::kCommand : 0);
    for (auto& k : kKeys) if (k.mac == e.keyCode) return P::valid(m, k.usb);
    return {0, 0};
}

inline NSString* keyName(ft::FrontPanel::Key k) {
    if (!k.code) return nil; using P = ft::FrontPanel;
    NSMutableString* s = [NSMutableString string];
    if (k.modifiers & P::kControl) [s appendString:@"⌃"]; if (k.modifiers & P::kOption) [s appendString:@"⌥"]; if (k.modifiers & P::kShift) [s appendString:@"⇧"]; if (k.modifiers & P::kCommand) [s appendString:@"⌘"];
    const KeyRow* row = nullptr; for (auto& r : kKeys) if (r.usb == k.code) row = &r;
    if (!row) { [s appendFormat:@"Key %d", k.code]; return s; }
    if (row->name) { [s appendString:@(row->name)]; return s; }
    TISInputSourceRef src = TISCopyCurrentKeyboardLayoutInputSource(); UniChar c[4]; UniCharCount n = 0; UInt32 dead = 0;
    CFDataRef d = src ? CFDataRef(TISGetInputSourceProperty(src, kTISPropertyUnicodeKeyLayoutData)) : nullptr;
    if (d) UCKeyTranslate(reinterpret_cast<const UCKeyboardLayout*>(CFDataGetBytePtr(d)), row->mac, kUCKeyActionDisplay, 0, LMGetKbdType(), kUCKeyTranslateNoDeadKeysMask, &dead, 4, &n, c);
    if (src) CFRelease(src);
    [s appendString:n ? [NSString stringWithCharacters:c length:n].uppercaseString : [NSString stringWithFormat:@"Key %d", k.code]]; return s;
}

} // namespace ui
