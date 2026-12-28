// Which models this build runs with real units: the list FTModels in the bundle's Info.plist (make ... MODELS="pro"), plan D38. Used by the driver and by the MIDI driver. A bundle without the list, or a tool, runs all.
#pragma once
#include "../core/ModelTable.h"
#include <CoreFoundation/CoreFoundation.h>
namespace ft {
inline bool released(CFBundleRef bundle, const Model& m) {
    auto list = bundle ? CFBundleGetValueForInfoDictionaryKey(bundle, CFSTR("FTModels")) : nullptr; if (!list || CFGetTypeID(list) != CFArrayGetTypeID()) return true;
    CFStringRef id = CFStringCreateWithCString(nullptr, m.id, kCFStringEncodingUTF8); const bool in = CFArrayContainsValue(CFArrayRef(list), CFRangeMake(0, CFArrayGetCount(CFArrayRef(list))), id); CFRelease(id); return in;
}
} // namespace ft
