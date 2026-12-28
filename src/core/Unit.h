// One connected unit of the mixer family: recognises it, pushes its state, follows its clock, and runs its engine.
// The state here is the truth: the unit is never asked what its mixer holds, it is told (F0068). Writes go out only when a value
// differs from what the unit last accepted; a failed write stays pending and is retried by poll().
#pragma once
#include "Engine.h"
#include "FrontPanel.h"
#include "Mix.h"

namespace ft {

class Unit {
public:
    Unit(Transport&, const Model&);

    UsbStatus attach(uint32_t rate, bool stream = true); // push everything, then stream. A plain unit is taken from macOS's own driver here
    void detach();
    UsbStatus startStream();                             // every call that starts or stops a stream takes the transport's lock
    void stopStream();
    bool firmwareKnown() const { return usb_.bcdDevice() == model_.bcdDevice; }       // reported only: nothing ever writes firmware
    const Model& model() const { return model_; }
    Engine* engine() { return engine_.get(); }           // hold the transport's lock while using it
    // Changes whenever sample time starts again from 0 (new stream, or a restart inside the engine). CoreAudio's timestamp seed.
    uint64_t timeline() const { return uint64_t(streams_) << 32 | (engine_ ? uint32_t(engine_->counters().restarts) : 0); }

    // Levels in dB, up to 0. Anything below -127.99 is silence. Inputs use Model::sourceOf...().
    void setMix(int input, int output, double db);       // single cross-points; setMix(Mix) is the usual way
    void setSend(int input, double db);
    void setReturn(int output, double db);               // outputs 0-3 on the 8R and Ultra, any on the C-series
    void setEffect(uint8_t program, double volume, double duration, double feedback);     // 0-1 each
    void resetMix();                                     // DAW channel n to output n at 0 dB, the rest silent
    const Mix& mix() const;
    void setMix(const Mix&);                      // the whole mix: cross-points, sends, returns, effect, DAW boost
    void setFrontPanel(const FrontPanel&);               // knob and button tables, on models that have them
    int pending() const;                                 // writes the unit has not accepted yet

    bool followRate = true;                              // poll() restarts the stream when an external clock changes rate; CoreAudio wants to be asked first
    uint32_t rate() const { return rate_; }
    bool externalClock() const { return external_; }
    UsbStatus setRate(uint32_t);
    UsbStatus setExternalClock(bool);
    UsbStatus setMode(const StreamMode&);                 // units with plain streams: what is on, and the depth. S/PDIF in on = the unit follows it. A rate the mode cannot carry is halved
    const StreamMode& mode() const { return model_.mode; }
    enum class Power { Unknown, Adapter, Bus, Restart }; // Restart: on the adapter now, but started on bus power and limited until it is power cycled
    struct Status {
        bool external = false, locked = true, reachable = true; uint32_t rate = 0, unitRate = 0; std::vector<float> inputs, daw, outputs, fxReturn;   // fxReturn: left and right of the effect, one effect per unit
        Power power = Power::Unknown; uint16_t inputsOff = 0, dawOff = 0, outputsOff = 0;       // channels lost to bus power or to a USB 1.1 port
    };
    const Status& poll();                                // 10-20 times a second: meters, lock, rate; retries pending writes

private:
    struct Value { Setup s; std::vector<uint8_t> want, sent; };        // sent empty = unknown to us
    size_t add(Setup);
    void put(size_t, std::vector<uint8_t>);
    bool flush(Value&);
    void flushAll();
    UsbStatus stream();                                  // the alternate-setting and rate sequence, then the engine
    UsbStatus streamPlain();
    std::vector<float> plainGains() const;               // volume and mute, for the stream's channels
    uint32_t arriving();                                 // the rate an outside clock delivers, from the packets since the last call; 0: cannot tell
    Reply get(uint8_t request, uint16_t value, uint16_t index, uint16_t length);

    Transport& usb_; Model model_; std::unique_ptr<Engine> engine_; std::unique_ptr<Mix> state_; std::vector<float> gains_;
    uint8_t playIface_ = 0, capIface_ = 0;
    std::vector<Value> values_; size_t mix_ = 0, send_ = 0, return_ = 0, effect_ = 0, front_ = 0;
    uint32_t rate_ = 0, streams_ = 0; bool external_ = false, attached_ = false, streaming_ = false; Status status_;
    UsbStatus take();                                                   // plain units: start afresh in our configuration
    bool held_ = false, untouched_ = false;                             // plain units: in our configuration; and nothing set since it was started afresh
    struct Setting { StreamMode mode; uint32_t rate = 0; } sent_;      // plain units: what the unit was started afresh for; rate 0 = start it afresh
    Engine::Arrived seen_; uint32_t heard_ = 0; int slips_ = 0;         // slips_: in a row, each within 10 s of its start
};

} // namespace ft
