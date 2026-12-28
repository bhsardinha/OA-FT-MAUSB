// One unit as the plug-in sees it: the driver core plus the threads around it. The audio thread only takes the transport's short lock;
// everything that talks to the unit runs on this object's queue.
#pragma once
#include "../core/Unit.h"
#include "State.h"
#include <atomic>
#include <memory>
#include <dispatch/dispatch.h>
#include <string>

namespace ft {

class Device {
public:
    struct Events {                                      // called on the device's queue
        std::function<void(uint32_t rate)> wantsRate;    // the external clock runs at another rate: ask CoreAudio to change
        std::function<void()> clockChanged;
        std::function<void(const StreamMode&)> wantsMode; // the user chose other streams: channels change, so CoreAudio has to be asked
        std::function<void(const Mix& was, const Mix& now)> mixChanged;   // tell the panel and CoreAudio's controls (only real changes)
        std::function<void()> settingsChanged;
        std::function<CFPropertyListRef(CFStringRef)> load; // CoreAudio's storage for plug-ins; load returns a copy or null
        std::function<void(CFStringRef, CFPropertyListRef)> save;
    };
    Device(std::unique_ptr<Transport>, std::string uid, std::string name);
    ~Device();
    void open(Events);                                   // pushes the mixer state, then polls

    const Model& model() const { return unit_->model(); }
    const std::string& uid() const { return uid_; }
    const std::string& name() const { return name_; }
    uint32_t rate() const { return rate_; }
    bool externalClock() const { return external_; }
    bool running() const { return clients_ > 0; }
    void quiet();                                                                                    // ends the streams for 10 s, whoever plays

    bool startIO();                                      // waits for the first timestamp, so CoreAudio never sees an unset clock
    void stopIO();
    void changeRate(uint32_t);                           // with IO stopped by CoreAudio, or before it starts
    void changeClock(bool external);
    void changeMode(const StreamMode&, uint32_t rate);   // units with plain streams; IO stopped by CoreAudio
    bool offers(uint32_t rate) const;                    // with S/PDIF as the clock of a plain unit: only the rate that arrives
    void refresh();                                      // after the Mac slept: the unit may have lost its state, so send everything again

    bool zeroTimestamp(double& sample, uint64_t& mach, uint64_t& seed);
    void read(double sampleTime, uint32_t frames, float*);
    void write(double sampleTime, uint32_t frames, const float*);
    void writeEncoded(double sampleTime, uint32_t frames, const int16_t* pairs);
    Engine::Counters counters();
    std::atomic<int> waits{0}, waitBy{0}, waitTook{0}, lateAge{0}, alone_{0};                          // microseconds between the last late read and the newest packet it saw

    Transport& transport() { return *usb_; }

    // For the panel (custom properties) and CoreAudio's controls. Any thread; changes reach the unit through the device's queue.
    Mix mix() const { Guard g(state_); return mix_; }
    void setMix(const Mix&);
    CFDictionaryRef copyMix() const { Guard g(state_); return copyPlist(mix_); }
    void setMix(CFDictionaryRef patch) { Mix x = mix(); readPlist(patch, x); setMix(x); }
    CFDictionaryRef copyInfo() const;
    CFDictionaryRef copyMeters();                       // also makes the poll run at 30 Hz for a while (plan M5)
    CFArrayRef copySceneNames() const;
    CFDictionaryRef copyScenes() const;                  // {name: mix}, for export
    bool scene(CFDictionaryRef command);                 // {"save"|"recall"|"delete": name}, {"rename": old, "to": new}, {"import": {name: mix}}, {"factory": true}
    void addFactoryScenes();
    CFDictionaryRef copySettings() const { Guard g(state_); return copyPlist(settings_); }
    void setSettings(CFDictionaryRef);
    CFDictionaryRef copyDiagnostics();
    uint32_t marginFrames(bool input) const;

private:
    void poll();
    std::unique_ptr<Transport> usb_; std::unique_ptr<Unit> unit_; const std::string uid_, name_;
    dispatch_queue_t queue_; dispatch_source_t timer_ = nullptr; Events events_;
    std::atomic<uint32_t> rate_{48000}; std::atomic<bool> external_{false}; std::atomic<int> clients_{0}; std::atomic<uint64_t> quietUntil_{0}; bool opened_ = false; uint32_t asked_ = 0;
    double lastSample_ = 0; uint64_t lastMach_ = 0, lastSeed_ = 0;
    void store();                                        // writes mix, scenes and settings a second after the last change
    mutable Lock state_; Mix mix_; Settings settings_; CFMutableDictionaryRef scenes_; Unit::Status status_; std::atomic<uint64_t> metersWanted_{0}; bool saving_ = false; int tick_ = 0;
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);   // false once the device is going away
    void saveNow();
};

} // namespace ft
