// Finds units: real ones through IOKit (every ID in the model table), emulated ones from the bundle's Info.plist key FTEmulatedUnits
// (test builds only), an array of model ids such as "ftu8r" or "c400:cable" (outputs wired to inputs).
#pragma once
#include "Device.h"
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <map>

namespace ft {

class Manager {
public:
    using Arrive = std::function<void(std::unique_ptr<Device>)>; using Leave = std::function<void(const std::string& uid)>; using Wake = std::function<void()>;
    void start(CFBundleRef, Arrive, Leave, Wake);
private:
    static void matched(void*, io_iterator_t); static void terminated(void*, io_iterator_t);
    static void power(void*, io_service_t, natural_t, void*);
    void add(io_service_t);
    dispatch_queue_t queue_ = nullptr; IONotificationPortRef port_ = nullptr; Arrive arrive_; Leave leave_; Wake wake_; io_connect_t root_ = 0; IONotificationPortRef powerPort_ = nullptr; io_object_t powerNote_ = 0;
    struct Present { std::string uid; uint32_t location; bool plain; };
    std::map<uint64_t, Present> present_;                // by IORegistry entry id
    std::map<uint32_t, uint64_t> refused_;               // by location: the entry of a unit that stayed with macOS
    void gone(uint64_t key);                             // tells CoreAudio, then looks whether something is plugged in there again
};

} // namespace ft
