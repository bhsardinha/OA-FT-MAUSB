// The real side of the transport seam: IOUSBLib, low-latency isochronous calls. Two ways to hold a unit: the mixer family's interfaces belong to
// no Apple driver and are claimed once; a plain unit (the Fast Track Pro) starts under Apple's driver, so reset() makes it enumerate again, selects
// our configuration with every driver kept off and claims its interfaces, each time (R36, R37). The first way has never met a real unit.
#pragma once
#include "../core/Transport.h"
#include <IOKit/IOKitLib.h>
#include <IOKit/IOCFPlugIn.h>
#include <IOKit/usb/IOUSBLib.h>
#include <map>
#include <memory>
#include <string>
#include <thread>

namespace ft {

class UsbTransport : public Transport {
public:
    static std::unique_ptr<UsbTransport> open(io_service_t device, std::string& why);
    ~UsbTransport() override;
    uint16_t productId() const override { return product_; }
    uint16_t bcdDevice() const override { return bcd_; }
    const UsbConfiguration& configuration() const override { return config_; }
    int packetsPerSecond() const override { return highSpeed_ ? 8000 : 1000; }
    Reply control(const Setup&, const std::vector<uint8_t>& out) override;
    uint64_t frameNow() override;
    uint8_t* allocate(size_t bytes, uint8_t endpoint) override;
    void release(uint8_t*) override;
    UsbStatus reset(uint8_t configuration) override;
    static uint64_t heldAt(uint32_t location);           // registry entry of the unit held there; 0: none, or one of our resets is under way and it is away for a moment
    static std::function<void(uint32_t location)>& lost();   // called when a unit does not come back from reset()
    UsbStatus submit(IsoTransfer&) override;
    void abort(uint8_t endpoint) override;
    void update(IsoTransfer&) override;
    void unplugged() { Guard g(lock); gone_ = true; }

private:
    using Interface = IOUSBInterfaceInterface300**;
    struct Block { Interface owner; IOUSBLowLatencyIsocFrame* frames; size_t count; };
    struct Ticket { UsbTransport* self; IsoTransfer* transfer; uint64_t serial; };
    UsbTransport() = default;
    using DeviceFace = IOUSBDeviceInterface650**;
    void claim(DeviceFace); void letGo(); void startThread();
    Interface ownerOf(uint8_t endpoint) const;           // null when its interface is not held
    static void finished(void* ref, IOReturn result, void*);
    UInt8 pipeFor(uint8_t endpoint, Interface& owner);
    static UsbStatus statusOf(IOReturn);

    uint16_t product_ = 0, bcd_ = 0; bool highSpeed_ = true, gone_ = false; UsbConfiguration config_;
    std::map<uint8_t, Interface> interfaces_; uint32_t location_ = 0; uint64_t entry_ = 0;
    std::map<uint8_t*, Block> blocks_; std::map<IsoTransfer*, uint64_t> live_; uint64_t serial_ = 0;
    std::thread thread_; CFRunLoopRef loop_ = nullptr; std::vector<CFRunLoopSourceRef> sources_;
};

} // namespace ft
