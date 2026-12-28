#import <Foundation/Foundation.h>
#include "Combined.h"
#include "MixView.h"
#include <CoreAudio/AudioHardware.h>
#include <algorithm>
#include <cmath>
#include <unistd.h>

namespace ft {

// macOS's resampler delays a unit by this many samples each way and tells nobody, so the clock unit is held back as much (measured on 14.8.9, F0129, F0130).
static const int kResamplerDelay = 48;

CFDictionaryRef copyDescription(const Combined& c) {
    NSMutableArray* subs = [NSMutableArray array];
    for (size_t i = 0; i < c.units.size(); i++) {
        NSMutableDictionary* s = [@{@kAudioSubDeviceUIDKey: @(c.units[i].c_str()), @kAudioSubDeviceDriftCompensationKey: @(i && !c.joined ? 1 : 0)} mutableCopy];
        if (i && !c.joined) s[@kAudioSubDeviceDriftCompensationQualityKey] = @127;
        if (!i && !c.joined) { s[@kAudioSubDeviceExtraInputLatencyKey] = @(kResamplerDelay); s[@kAudioSubDeviceExtraOutputLatencyKey] = @(kResamplerDelay); }
        [subs addObject:s];
    }
    return CFDictionaryRef(CFBridgingRetain(@{@kAudioAggregateDeviceUIDKey: @(kCombinedUid), @kAudioAggregateDeviceNameKey: @(c.name.c_str()), @"master": @(c.units.empty() ? "" : c.units[0].c_str()), @kAudioAggregateDeviceSubDeviceListKey: subs}));
}

Combined readDescription(CFTypeRef p) {
    Combined c; NSDictionary* d = (__bridge NSDictionary*)p; if (![d isKindOfClass:NSDictionary.class]) return c;
    NSString* name = d[@kAudioAggregateDeviceNameKey]; if ([name isKindOfClass:NSString.class]) c.name = name.UTF8String;
    NSString* clock = d[@"master"]; NSArray* subs = d[@kAudioAggregateDeviceSubDeviceListKey]; int drift = 0; bool clockDrift = false;
    if (![subs isKindOfClass:NSArray.class]) return c;
    for (NSDictionary* s in subs) {
        NSString* uid = [s isKindOfClass:NSDictionary.class] ? s[@kAudioSubDeviceUIDKey] : nil; if (![uid isKindOfClass:NSString.class]) continue;
        NSNumber* n = s[@kAudioSubDeviceDriftCompensationKey]; const bool on = [n isKindOfClass:NSNumber.class] && n.intValue, first = [uid isEqual:clock];
        c.units.insert(first ? c.units.begin() : c.units.end(), uid.UTF8String); if (first) clockDrift = on; else drift += on;
    }
    c.joined = !drift; c.whole = !clockDrift && (!drift || drift == int(c.units.size()) - 1); return c;
}

Combined madeCombined(Link& l) { CFDictionaryRef d = l.copyAggregate(); Combined c = readDescription(d); if (d) CFRelease(d); return c; }

static uint32_t idOf(const std::vector<UnitRef>& units, const std::string& uid) { for (auto& u : units) if (u.uid == uid) return u.id; return 0; }

// The units that a joined device put on their S/PDIF clock go back to their own, except those `next` keeps there.
static void letGo(Link& l, const Combined& was, const Combined& next) {
    if (!was.joined) return; const auto units = l.units();
    for (size_t i = 1; i < was.units.size(); i++) {
        const auto at = std::find(next.units.begin(), next.units.end(), was.units[i]); if (next.joined && at != next.units.end() && at != next.units.begin()) continue;
        if (uint32_t id = idOf(units, was.units[i])) l.setExternal(id, false);
    }
}

bool makeCombined(Link& l, const Combined& c) {
    const auto units = l.units(); std::vector<uint32_t> ids; for (auto& u : c.units) { ids.push_back(idOf(units, u)); if (!ids.back()) return false; }
    if (ids.size() < 2 || c.name.empty()) return false;
    const Combined was = madeCombined(l); letGo(l, was, c);
    const double rate = l.rate(ids[0]);
    for (size_t i = 1; i < ids.size(); i++) if (std::fabs(l.rate(ids[i]) - rate) > 1 && !l.external(ids[i])) l.setRate(ids[i], rate);
    auto ready = [&] { for (size_t i = 1; i < ids.size(); i++) if (!l.external(ids[i]) && std::fabs(l.rate(ids[i]) - rate) > 1) return false; return true; };
    for (int k = 0; k < 100 && !ready(); k++) usleep(20000);
    if (c.joined) for (size_t i = 1; i < ids.size(); i++) if (!l.external(ids[i]) && !l.setExternal(ids[i], true)) return false;
    CFDictionaryRef d = copyDescription(c); const bool ok = l.setAggregate(d); CFRelease(d);
    if (!ok && was.exists()) { CFDictionaryRef old = copyDescription(was); l.setAggregate(old); CFRelease(old); }
    return ok;
}

bool removeCombined(Link& l) { const Combined was = madeCombined(l); if (!was.exists()) return true; if (!l.setAggregate(nullptr)) return false; letGo(l, was, Combined()); return true; }

UnitState stateOf(Link& l, const Combined& c, size_t i) {
    const auto units = l.units(); const uint32_t id = idOf(units, c.units[i]), clock = idOf(units, c.units[0]); if (!id) return UnitState::Gone;
    CFPropertyListRef p = l.copy(id, kMetersSel); if (!p) return UnitState::Silent; const MeterState m = readMeters(CFDictionaryRef(p)); CFRelease(p);
    if (!m.reachable) return UnitState::Silent;
    if (i && c.joined && !m.external) return UnitState::InternalClock;
    if (!m.locked) return UnitState::Searching;
    return clock && std::fabs(l.rate(id) - l.rate(clock)) > 1 ? UnitState::OtherRate : UnitState::Fine;
}

} // namespace ft
