// The real side: finds the MIDI interface of the units we drive and moves bytes with IOUSBLib. Run with a real Fast Track Pro (midiwatch, R38); never with an 8R or an Ultra: none exists here.
#pragma once
#include "Port.h"
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <functional>
#include <map>
#include <thread>

namespace ft { namespace midi {

class UsbPort;

// A thread of our own for everything USB. It starts when the driver is made, before macOS starts any MIDI driver, so that our units' ports are taken
// before Apple's driver looks for them; it leaves a port that is in use alone (R28 note, "Who gets the port").
class UsbWatch {
public:
    using Arrive = std::function<void(std::shared_ptr<Port>)>; using Leave = std::function<void(std::shared_ptr<Port>)>;
    ~UsbWatch() { stop(); }
    void start(Arrive, Leave);                                                                  // returns when the units already connected have been looked at
    void stop();
private:
    struct Watched { std::shared_ptr<UsbPort> port; io_object_t note = 0; };
    static void matched(void*, io_iterator_t); static void changed(void*, io_service_t, natural_t type, void*);
    void take(io_iterator_t);
    // A unit with plain streams: the sound driver sets it up with macOS's drivers kept off, and macOS announces no interface then. So the device is awaited,
    // and the port looked for until it shows up. In the configuration macOS picks by itself the port is macOS's own.
    static void deviceMatched(void*, io_iterator_t); void takeDevice(io_iterator_t); void look(uint64_t device, int triesLeft);
    void adopt(io_service_t, const std::shared_ptr<UsbPort>&);
    Arrive arrive_; Leave leave_; std::thread thread_; CFRunLoopRef loop_ = nullptr; IONotificationPortRef notes_ = nullptr;
    std::vector<io_iterator_t> iterators_; std::map<uint64_t, Watched> ports_;
};

}} // namespace ft::midi
