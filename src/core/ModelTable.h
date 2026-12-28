// The model table: one row per supported unit. Core code never names a product; it reads the row.
// Every value cites its fact (docs/re/facts.tsv) in ModelTable.cpp.
#pragma once
#include "Usb.h"

namespace ft {

enum class ControlStyle { Audio1Units, Audio2Units, None };   // how mixer, effects and clock are addressed
enum class ClockSelect  { CaptureAlt2, ClockSelector, None };

constexpr int kNone = -1;

// What the user chose on a unit with plain stereo streams.
struct StreamMode {
    bool out[2] = {true, true}, in[2] = {true, false}; bool deep = true;       // deep: 24-bit. The defaults are M-Audio's (F0133)
    bool ac3 = false;                                 // encoded sound to S/PDIF out, nothing else runs; picked by the player through the stream's format, never saved
    bool operator==(const StreamMode& o) const { return out[0] == o.out[0] && out[1] == o.out[1] && in[0] == o.in[0] && in[1] == o.in[1] && deep == o.deep && ac3 == o.ac3; }
    int pairs() const { return ac3 ? 1 : out[0] + out[1] + in[0] + in[1]; }
    bool fits(uint32_t rate) const { return pairs() > 0 && (deep && !ac3 ? pairs() <= (rate > 48000 ? 1 : 3) : rate <= 48000); }    // USB 1.1 carries no more (F0079, F0158)
};

struct Model {
    const char* id; const char* name;
    uint16_t productId, bcdDevice;
    ControlStyle control; ClockSelect clockSelect;
    uint8_t hardwareInputs, hardwareOutputs, dawChannels;
    uint8_t mixerUnit, mixerInputs, mixerOutputs;     // mixerInputs counts the effect returns where they are mixer inputs
    uint8_t sendUnit, sendInputs;                     // Audio1Units: the sends are one more mixer output, sendUnit 0
    uint8_t effectsUnit, returnsUnit;                 // returnsUnit 0: the returns are mixer inputs
    int regHostControl, regButtonTable, regButtonPosition, regTransportTable, regMasterKnob, regPowerMode, regMeters;
    uint8_t statusBytes;
    uint32_t noLockRate;                              // rate the unit falls back to with S/PDIF selected and no signal
    uint16_t busInputsOff, busOutputsOff;             // channel masks lost without the power adapter (inputs: M-Audio's panel covers the same strips, F0117)
    uint8_t midiPacket;                               // bytes the MIDI port takes per USB transfer when we drive it (F0121); 0: macOS's own driver does (D22)

    // Mixer input index (0-based) of a source.
    int sourceOfHardware(int ch) const { return control == ControlStyle::Audio1Units ? ch : dawChannels + ch; }
    int sourceOfDaw(int ch) const      { return control == ControlStyle::Audio1Units ? hardwareInputs + ch : ch; }
    int sourceOfReturn(int side) const { return dawChannels + hardwareInputs + side; }
    // Frames at a rate: the safety margin of input and of output, and the fixed delay of the unit (F0064, F0107). The C-series input margin is
    // 1.38 times the output's, as M-Audio's kext does on macOS 10.11 and later (F0145).
    struct Latency { uint32_t rate; uint16_t marginIn, marginOut, input, output; } latency[4];
    // On a USB 1.1 port (F0111): fewer stream channels, 48 kHz at most, no S/PDIF clock, no status block. channels 0 = not known.
    struct FullSpeed { uint8_t channels; Latency latency[2]; } fullSpeed;
    // A unit without a mixer: stereo interfaces that are switched on one by one (the Fast Track Pro). configuration 0 = not such a unit.
    struct Plain { uint8_t configuration, out[2], in[2]; bool bigEndian24; } plain = {};      // interface numbers; in[1] is S/PDIF and, when on, the clock (F0136)
    bool isPlain() const { return plain.configuration != 0; }
    StreamMode mode = {};                             // what is switched on: changes in a unit's own copy of the row only
    void prepare(UsbConfiguration& c) const { for (auto& a : c.alts) a.bigEndian = plain.bigEndian24 && a.bytesPerSample == 3; }
    // The alternate setting of an interface for a mode, from the descriptors: outputs are asynchronous when S/PDIF is the clock (F0135). S/PDIF in alone
    // takes the setting that carries every rate, as M-Audio's driver does: the source may change to any of them.
    static const AltSetting* plainSetting(const UsbConfiguration& c, uint8_t interface, bool out, const StreamMode& m, uint32_t rate) {
        if (m.ac3) { for (auto& a : c.alts) if (a.interface == interface && a.data.address && !a.pcm()) return &a; return nullptr; }
        if (m.in[1] && m.fits(96000)) rate = 96000;
        for (auto& a : c.alts) if (a.interface == interface && a.data.address && a.pcm() && a.bytesPerSample == (m.deep ? 3 : 2) && a.supports(rate) && (!out || a.async() == m.in[1])) return &a;
        return nullptr;
    }
    bool hasMixer() const { return control != ControlStyle::None; }
    bool usb1 = false;                                // this row is the USB 1.1 layout: made by atSpeed(), never in the table
    Model atSpeed(bool high) const {
        Model m = *this; if (high || !fullSpeed.channels) return m;
        m.usb1 = true; m.clockSelect = ClockSelect::None; m.statusBytes = 0;
        for (int i = 0; i < 4; i++) m.latency[i] = i < 2 ? fullSpeed.latency[i] : Latency{};
        return m;
    }
    // The stream's channels. The mixer keeps its size at any speed, so a saved mix always fits.
    int streamInputs() const  { return isPlain() ? 2 * (mode.in[0] + mode.in[1]) : usb1 ? fullSpeed.channels : hardwareInputs; }
    int streamOutputs() const { return isPlain() ? mode.ac3 ? 2 : pcmOutputs() : usb1 ? fullSpeed.channels : dawChannels; }
    int pcmOutputs() const { return isPlain() ? 2 * (mode.out[0] + mode.out[1]) : streamOutputs(); }
    int volumes() const { return mode.ac3 ? 0 : streamOutputs(); }                    // output channels with a volume: encoded sound has none
    int outputPair(int k) const { return isPlain() && !mode.out[0] ? k + 1 : k; }     // the unit's output pair behind the stream's pair k
    uint32_t maxRate() const  { return usb1 ? 48000 : 96000; }
    const Latency& latencyAt(uint32_t rate) const { for (auto& l : latency) if (l.rate == rate) return l; return latency[1]; }
    int knobPairs() const { return regMasterKnob == kNone ? 0 : mixerOutputs / 2 - 1; }    // the analog pairs; the last pair is S/PDIF
    // Request for mixer cross-point (input, output), both 0-based.
    uint16_t nodeValue(int in, int out) const {
        return control == ControlStyle::Audio1Units ? uint16_t((in + 1) | (out + 1) << 8) : uint16_t(0x100 + in * mixerOutputs + out);
    }
    uint16_t unitIndex(uint8_t unit) const { return uint16_t(unit << 8 | (control == ControlStyle::Audio2Units ? 1 : 0)); }
};

const Model* modelTable(size_t& count);
const Model* findModel(uint16_t productId);

constexpr uint16_t kVendorId = 0x0763;
constexpr int16_t  kSilence = int16_t(0x8000);
int16_t levelFromDb(double db, double maxDb);         // F0051
double  gainFromLevel(int16_t level);

} // namespace ft
