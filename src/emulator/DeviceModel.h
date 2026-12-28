// E1: one emulated Fast Track unit. Deterministic, no I/O, no wall clock: tick() advances one USB (micro)frame.
// The unit is what its descriptors say (Descriptors.inc, rebuilt from real units) plus the decoded control protocol.
// The emulator is never the spec: provenance() labels every behaviour.
#pragma once
#include "../core/ModelTable.h"
#include <set>
#include <cmath>
#include <deque>
#include <functional>
#include <random>
#include <string>

namespace ft { namespace emu {

enum class PowerOn { Silent, PassThrough, AllOpen, Random };   // the real power-on mixer state is unknown
enum class Label { Verified, Decoded, Reported, Inferred, Assumed, Unknown };
const char* labelName(Label);

struct Behaviour { const char* what; Label label; const char* evidence; };

struct Tone { double hz = 0, amplitude = 0; };

class DeviceModel {
public:
    explicit DeviceModel(const Model& model, PowerOn state = PowerOn::Silent, uint32_t seed = 1, bool fullSpeed = false);   // fullSpeed: on a USB 1.1 port

    DeviceModel(const DeviceModel&) = delete;                                // streams point into configs_
    DeviceModel& operator=(const DeviceModel&) = delete;

    const Model& model() const { return model_; }
    const std::vector<uint8_t>& deviceDescriptor() const { return device_; }
    const std::vector<std::vector<uint8_t>>& configurations() const { return rawConfigs_; }
    const UsbConfiguration& configuration() const { return configs_[configIndex_]; }
    bool highSpeed() const { return !fullSpeed_ && device_[3] >= 2; }
    int ticksPerSecond() const { return highSpeed() ? 8000 : 1000; }
    std::vector<Behaviour> provenance() const;

    // --- what the host does ---
    Reply control(const Setup&, const std::vector<uint8_t>& out = {});
    void isoOut(uint8_t endpoint, const uint8_t* data, size_t length);       // one packet
    const std::vector<uint8_t>& isoIn(uint8_t endpoint) const;               // the packet of the last tick
    bool interruptIn(std::vector<uint8_t>& report);                          // C-series buttons (HID)
    void tick();

    // --- what the world does to the unit ---
    void setDrift(double ppm) { drift_ = ppm; }
    void setSpdif(uint32_t rate) { spdifRate_ = rate; }                      // 0 = no signal
    void setLoopback(bool on) { loopback_ = on; }                            // a cable from output n to input n
    void setAdapter(bool present) { adapter_ = present; }                    // plugged in or out while running; replug() is the power cycle
    void setFirmware(uint16_t bcd) { device_[12] = uint8_t(bcd); device_[13] = uint8_t(bcd >> 8); }
    std::function<void(uint64_t frame, double* inputs)> source;              // replaces the test tones; may overwrite cabled inputs
    double soundTime() const { return soundTime_; }                          // for `source`: when this frame is sampled, in seconds of tick() time
    std::function<void(const double* outputs)> tap;                          // every output frame, as it leaves the unit
    std::function<void(int16_t, int16_t)> encoded;                           // every frame of an encoded stream, as it leaves S/PDIF out
    void setInput(int channel, Tone t) { tones_[size_t(channel)] = t; }
    bool plugged() const { return plugged_; }
    void unplug();
    void replug(PowerOn state = PowerOn::Silent);
    void slip() { for (auto& st : streams_) if (!st.out) st.slipped = true; }     // plain units: the inputs lose their place inside a sample
    void stallNext(int requests) { stall_ = requests; }
    void timeoutNext(int requests) { timeout_ = requests; }
    void zeroLengthNext(int packets) { zeroLength_ = packets; }
    void pressMulti();
    void pressTransport(int button);                                         // 0..4

    // --- what we can look at ---
    uint64_t ticks() const { return ticks_; }
    uint32_t rate() const { return actualRate(); }
    bool externalClock() const { return external_; }
    bool locked() const { return spdifRate_ != 0; }
    uint8_t altSetting(uint8_t interface) const { return interface < 8 ? alt_[interface] : 0; }
    int16_t mixerLevel(int in, int out) const { return mixer_[size_t(in)][size_t(out)]; }
    int16_t sendLevel(int in) const { return send_[size_t(in)]; }
    int16_t returnLevel(int ch) const { return returns_[size_t(ch)]; }
    double outputPeakDb(int ch) const { return 20 * std::log10(outPeak_[size_t(ch)]); }   // -inf when silent
    void resetPeaks();
    struct Counters { uint64_t underruns = 0, overruns = 0, badPackets = 0, unknownRequests = 0, firmwareAttempts = 0; };
    const Counters& counters() const { return counters_; }
    std::set<size_t> outSizes;                             // frames per output packet seen so far
    const std::string& lastUnknown() const { return lastUnknown_; }

private:
    static constexpr int kMax = 16;
    struct Stream {                              // an active alternate setting with a data endpoint
        const AltSetting* alt = nullptr; bool out = false; size_t firstChannel = 0;
        bool slipped = false; uint8_t carry = 0;                         // IN side: one byte out of place
        std::vector<uint8_t> packet, feedbackPacket;                     // IN side
        std::vector<int32_t> ring; size_t read = 0, fill = 0; bool primed = false;   // OUT side, in frames
    };
    void resetControls(PowerOn);
    Reply answer(const Setup&, const std::vector<uint8_t>& out);
    Reply standard(const Setup&);
    Reply audio1(const Setup&, const std::vector<uint8_t>&);
    Reply audio2(const Setup&, const std::vector<uint8_t>&);
    Reply endpointRate(const Setup&, const std::vector<uint8_t>&);
    Reply level(bool set, int16_t& slot, const std::vector<uint8_t>& out);
    Reply bytes(bool set, uint8_t* slot, size_t n, const std::vector<uint8_t>& out);
    Reply unknown(const Setup&, const char* why);
    Reply setInterface(uint8_t interface, uint8_t alt);
    std::vector<uint8_t> status();
    void refreshGains();
    uint32_t actualRate() const;
    void mixFrame(const double* hardware, const double* daw, double* out);
    bool popFrame(Stream&, double* daw);
    void keyReport(uint8_t modifier, uint8_t key);

    Model model_; bool fullSpeed_ = false;
    std::vector<uint8_t> device_;
    std::vector<std::vector<uint8_t>> rawConfigs_;
    std::vector<UsbConfiguration> configs_;
    size_t configIndex_ = 0;
    uint8_t alt_[8] = {}; bool used_[8] = {};    // used: has streamed since the unit started
    std::vector<Stream> streams_;

    int16_t mixer_[kMax][kMax], send_[kMax], returns_[4], trims_[2][6];
    double mixGain_[kMax][kMax], sendGain_[kMax], returnGain_[4];
    bool gainsDirty_ = true;
    uint8_t program_ = 0, effectVolume_ = 0, effectFeedback_ = 0; uint16_t effectDuration_ = 0;
    uint8_t hostControl_ = 0, masterKnob_ = 3, buttonPosition_ = 0, buttonTable_[16] = {}, transportTable_[10] = {}, diagnostics_[4] = {};
    bool buttonPressed_ = false;

    uint32_t setRate_ = 44100, spdifRate_ = 0;
    bool external_ = false, adapter_ = true, startedOnBus_ = false, plugged_ = true;
    double drift_ = 0, phase_ = 0, soundTime_ = 0, cable_[kMax] = {}; bool loopback_ = false;
    uint64_t ticks_ = 0, frames_ = 0;
    int stall_ = 0, timeout_ = 0, zeroLength_ = 0;

    Tone tones_[kMax];
    double outPeak_[kMax] = {};
    double meterIn_[kMax] = {}, meterDaw_[kMax] = {}, meterOut_[kMax] = {}, meterReturn_[2] = {}, meterSend_ = 0;
    std::deque<std::vector<uint8_t>> reports_;
    std::vector<uint8_t> empty_;
    Counters counters_;
    std::string lastUnknown_;
};

}} // namespace ft::emu
