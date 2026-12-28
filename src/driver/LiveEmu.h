// An emulated unit in real time: EmuTransport moved along by a thread on the Mac's clock. For building and trying the plug-in without
// hardware; not part of a release build.
#pragma once
#include "../emulator/EmuTransport.h"
#include "Time.h"
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/thread_policy.h>
#include <string>
#include <thread>
#include <unistd.h>

namespace ft {

class LiveEmu : public Transport {
public:
    // options: ":cable" outputs wired to inputs, ":usb1" on a USB 1.1 port, ":bus" without the adapter, ":restart" started without it, plugged in since,
    // ":ppm-100" its crystal's error (else +30), ":room" inputs 3 and 4 hear one sound common to all units (roomSound), late by the model's converter,
    // ":spdif" a steady 48 kHz clock at its S/PDIF input
    LiveEmu(const Model& m, const std::string& options) : unit(m, emu::PowerOn::Random, 1, options.find(":usb1") != std::string::npos), emu_(unit) {
        auto has = [&](const char* o) { return options.find(o) != std::string::npos; };
        if (has(":bus") || has(":restart")) { unit.setAdapter(false); unit.replug(emu::PowerOn::Random); unit.setAdapter(has(":restart")); }
        unit.setLoopback(has(":cable")); if (has(":spdif")) unit.setSpdif(48000); { const size_t p = options.find(":ppm"); unit.setDrift(p == std::string::npos ? 30 : atof(options.c_str() + p + 4)); } emu_.controlPackets = 0;
        start_ = machToNanos(mach_absolute_time()); first_ = emu_.frameNow(); emu_.startNanos = start_ - double(first_) * 1e9 / emu_.packetsPerSecond();
        if (has(":room")) unit.source = [this](uint64_t, double* in) { const uint32_t r = unit.rate(); in[2] = in[3] = roomSound(start_ * 1e-9 + unit.soundTime() - double(unit.model().latencyAt(r).input) / r); };
        thread_ = std::thread([this] {
            const double ms = double(nanosToMach(1e6));      // hardware does not wait for the processor: run this ahead of everything else
            thread_time_constraint_policy_data_t p = {uint32_t(ms / 2), uint32_t(ms / 5), uint32_t(ms / 2), TRUE};
            thread_policy_set(mach_thread_self(), THREAD_TIME_CONSTRAINT_POLICY, thread_policy_t(&p), THREAD_TIME_CONSTRAINT_POLICY_COUNT);
            while (!quit_) {
                { Guard g(lock); uint64_t want = first_ + uint64_t((machToNanos(mach_absolute_time()) - start_) * 1e-9 * emu_.packetsPerSecond()), now = emu_.frameNow(); if (want > now) emu_.advance(want - now); }
                mach_wait_until(mach_absolute_time() + nanosToMach(4e5));
            }
        });
    }
    static double roomSound(double t) { return .25 * std::sin(2 * M_PI * std::fmod(t * 11.71875, 1)) + .25 * std::sin(2 * M_PI * std::fmod(t * 997, 1)); }   // aggcheck.cpp knows both tones
    ~LiveEmu() override { quit_ = true; thread_.join(); }
    uint16_t productId() const override { return emu_.productId(); }
    uint16_t bcdDevice() const override { return emu_.bcdDevice(); }
    const UsbConfiguration& configuration() const override { return emu_.configuration(); }
    int packetsPerSecond() const override { return emu_.packetsPerSecond(); }
    Reply control(const Setup& s, const std::vector<uint8_t>& out) override { Reply r; { Guard g(lock); r = emu_.control(s, out); } usleep(1000); return r; }
    uint64_t frameNow() override { return emu_.frameNow(); }
    uint8_t* allocate(size_t n, uint8_t endpoint) override { return emu_.allocate(n, endpoint); }
    UsbStatus reset(uint8_t configuration) override { UsbStatus r; { Guard g(lock); emu_.resetMs = 0; r = emu_.reset(configuration); } usleep(300000); return r; }     // the real unit is away about this long
    void release(uint8_t* p) override { emu_.release(p); }
    UsbStatus submit(IsoTransfer& t) override { return emu_.submit(t); }
    void abort(uint8_t ep) override { emu_.abort(ep); }

    void hold(double ms) { Guard g(lock); emu_.hold(uint64_t(ms * emu_.packetsPerSecond() / 1000)); }     // the driver's USB thread does not run for a while
    emu::DeviceModel unit;                               // hold `lock` to touch it
private:
    emu::EmuTransport emu_; double start_ = 0; uint64_t first_ = 0; std::atomic<bool> quit_{false}; std::thread thread_;
};

} // namespace ft
