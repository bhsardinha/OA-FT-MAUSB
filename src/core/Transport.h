// The transport seam: everything the driver asks of USB. Two implementations: IOUSBLib (R19) and the emulator (EmuTransport).
// Isochronous I/O follows Apple's low-latency calls: buffers and packet lists are memory shared with the hardware. A packet's size
// is fixed when its transfer is submitted; its data is read (OUT) or written (IN) when its microframe comes.
#pragma once
#include "Lock.h"
#include "Usb.h"
#include <functional>
#include <string>

namespace ft {

struct IsoPacket {
    uint16_t requested = 0, actual = 0;
    bool done = false;                     // set by the transport as each packet completes, before the transfer does
    UsbStatus status = UsbStatus::Ok;
    uint64_t hostTime = 0;                 // nanoseconds, when the packet completed
};

struct IsoTransfer {
    uint8_t endpoint = 0;
    uint64_t firstPacket = 0;              // absolute (micro)frame number of packets[0]
    std::vector<IsoPacket> packets;
    uint8_t* buffer = nullptr;             // from allocate(); packet i starts at the sum of the requested sizes before it
    std::function<void(IsoTransfer&, UsbStatus)> completed;      // NoDevice: unplugged; Aborted: abort() or alt 0
    // The transport calls a copy of `completed`: the callback may submit the same transfer again.
};

// Threads: `lock` guards the stream engine. submit(), abort(), update(), frameNow(), allocate() and release() are called with it held, and
// completions are delivered with it held. control() can take milliseconds and is called without it.
class Transport {
public:
    Lock lock;
    virtual ~Transport() = default;
    virtual uint16_t productId() const = 0;
    virtual uint16_t bcdDevice() const = 0;
    virtual const UsbConfiguration& configuration() const = 0;
    virtual int packetsPerSecond() const = 0;                    // 8000 high speed, 1000 full speed

    virtual Reply control(const Setup&, const std::vector<uint8_t>& out = {}) = 0;       // blocking; SET_INTERFACE included

    // Makes the unit start afresh (as if replugged) and selects `configuration`. Blocking, up to a few seconds; every stream must have ended and every
    // buffer been released. 0 = leave the unit to macOS, for good. Units that never need it (Model::plain) keep the default.
    virtual UsbStatus reset(uint8_t configuration) { (void)configuration; return UsbStatus::Stall; }

    bool taken = false;                                          // reset() was done already, before the unit was shown (driver/Manager.cpp)

    virtual uint64_t frameNow() = 0;                             // absolute (micro)frame number
    virtual uint8_t* allocate(size_t bytes, uint8_t endpoint) = 0;
    virtual void release(uint8_t*) = 0;
    virtual void update(IsoTransfer&) {}                         // refresh `packets` of a transfer still under way
    virtual UsbStatus submit(IsoTransfer&) = 0;                  // TooLate when firstPacket has passed
    virtual void abort(uint8_t endpoint) = 0;                    // returns when no transfer of the endpoint is in use any more
};

} // namespace ft
