// E2: the emulated side of the transport seam. Simulated time only moves in advance() (and while a control request is under way), so
// runs are repeatable and faster than real time. One object per emulated unit.
#pragma once
#include "../core/Transport.h"
#include "DeviceModel.h"
#include <deque>
#include <map>
#include <memory>

namespace ft { namespace emu {

class EmuTransport : public Transport {
public:
    explicit EmuTransport(DeviceModel& d) : unit_(d) {}

    uint16_t productId() const override { return le16(&unit_.deviceDescriptor()[10]); }
    uint16_t bcdDevice() const override { return le16(&unit_.deviceDescriptor()[12]); }
    const UsbConfiguration& configuration() const override { return unit_.configuration(); }
    int packetsPerSecond() const override { return unit_.ticksPerSecond(); }
    Reply control(const Setup&, const std::vector<uint8_t>& out = {}) override;
    UsbStatus reset(uint8_t configuration) override;
    uint64_t frameNow() override { return now_; }
    uint8_t* allocate(size_t n, uint8_t) override { return new uint8_t[n](); }
    void release(uint8_t* p) override { delete[] p; }
    UsbStatus submit(IsoTransfer&) override;
    void abort(uint8_t endpoint) override;

    void advance(uint64_t packets);
    void advanceMs(double ms) { advance(uint64_t(ms * packetsPerSecond() / 1000)); }
    double hostNanos() const { return startNanos + double(now_) * 1e9 / packetsPerSecond() * (1 + hostPpm); }

    int controlPackets = 8;                      // how long a control request takes (1 ms; Windows needed 3 to 5 on a real 8R)
    int resets = 0; double resetMs = 300;        // starting afresh: 0.19 to 0.85 s on a real Pro (F0164)
    int completionDelay = 2;                     // packets between the end of a transfer and its callback
    double startLeadMs = 40;                     // how far ahead the first packet of a stream must be, or it is refused as too late. Assumed: what
                                                 // M-Audio's 2018 kext gives macOS 10.11 and later (F0144); what a real Mac needs is H26
    int inputDelay = 0;                          // packets until the Mac sees an input packet that has arrived
    uint64_t refused = 0;                        // transfers refused as too late
    double startNanos = 0;                       // host time of packet 0 (live use)
    double jitterNanos = 0, hostPpm = 0;         // noise on packet times; the Mac's clock against USB time
    void hold(uint64_t packets) { heldUntil_ = now_ + packets; }      // the driver's thread does not run for a while
    void failInput(int packets) { failInput_ = packets; }             // input packets that arrive damaged
    void cutInput(int packets) { cutInput_ = packets; }               // input packets that arrive with half their frames
    std::vector<Setup> log; bool logging = false;

private:
    struct Queued { IsoTransfer* t; size_t offset; };
    struct Finished { IsoTransfer* t; UsbStatus status; uint64_t due; };
    struct Unseen { IsoTransfer* t; IsoPacket* packet; uint64_t due; };
    void deliver();
    DeviceModel& unit_; uint64_t now_ = 80000, heldUntil_ = 0; int failInput_ = 0, cutInput_ = 0; bool gone_ = false;
    std::map<uint8_t, std::deque<Queued>> pipes_; std::deque<Finished> finished_; std::deque<Unseen> unseen_;
    std::mt19937 rng_{7};
};

}} // namespace ft::emu
