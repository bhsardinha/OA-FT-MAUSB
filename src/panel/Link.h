// How the panel reaches the driver: CoreAudio properties on each unit's device (the installed driver), or the same calls made directly on
// the driver bundle loaded into the panel (demo mode, emulated units, nothing installed). The selectors are the driver's ('ftIN', 'ftMX',
// 'ftMT', 'ftSC', 'ftST', 'ftDG'; src/driver/PlugIn.cpp) and the format is src/driver/State.cpp's, which the panel shares.
#pragma once
#include <CoreFoundation/CoreFoundation.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ft {

constexpr uint32_t kInfoSel = 'ftIN', kMixSel = 'ftMX', kMetersSel = 'ftMT', kScenesSel = 'ftSC', kSceneDataSel = 'ftSX', kSettingsSel = 'ftST', kDiagSel = 'ftDG';

constexpr const char* kCombinedUid = "com.openaudio.ftmausb.combined";    // our aggregate device (Combined.h)

struct UnitRef { uint32_t id = 0; std::string uid, name; };

class Link {
public:
    virtual ~Link() {}
    virtual std::vector<UnitRef> units() = 0;                                  // our units only, in the order macOS lists them
    virtual CFPropertyListRef copy(uint32_t unit, uint32_t selector) = 0;      // a panel property; the caller releases it; null if missing
    virtual bool set(uint32_t unit, uint32_t selector, CFPropertyListRef) = 0;
    virtual double rate(uint32_t unit) = 0;
    virtual bool setRate(uint32_t unit, double) = 0;
    virtual bool external(uint32_t unit) = 0;                                  // clock source: S/PDIF
    virtual bool setExternal(uint32_t unit, bool) = 0;
    virtual CFDictionaryRef copyAggregate() = 0;                               // the description of our aggregate device as macOS holds it; null if there is none
    virtual bool setAggregate(CFDictionaryRef) = 0;                            // makes it, in place of the one there is; null removes it; waits until it is done
    virtual std::string driverPath() const = 0;                                // the driver bundle: installed, or the demo's
    virtual std::string describe() const = 0;                                  // "CoreAudio" or the demo bundle
    std::function<void()> unitsChanged;                                       // on the main queue
    std::function<void(uint32_t unit)> changed;                                // the mix, settings, rate or clock of a unit changed; main queue

    static std::unique_ptr<Link> coreAudio();
    static std::unique_ptr<Link> plugIn(const char* bundlePath, std::string& error);
};

} // namespace ft
