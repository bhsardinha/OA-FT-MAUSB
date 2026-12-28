// The stream engine: isochronous rings, implicit-feedback pacing, sample timeline and zero timestamps. No CoreAudio and no USB calls
// of its own: it talks to a Transport. Geometry and pacing follow the official driver (R09: F0060-F0064) with one change: the pacing
// correction compares positions on every packet instead of running once, so it also heals after a gap.
// A direction may have several streams (the Fast Track Pro's stereo pairs): they start on the same frame and their channels lie side by
// side. One input stream, the master, carries the timeline. Without inputs the outputs run at the nominal rate and carry it.
// Pace: M-Audio has two ways and so do we. Input (its "linked" classes: every mixer unit, the Pro on S/PDIF clock): outputs copy the input's packet sizes.
// Nominal (its "adaptive" classes: the Pro when the Mac is the clock): fixed packet sizes, the unit follows them (R38).
// Threading: calls must not overlap; the plug-in decides how (R20).
#pragma once
#include "ModelTable.h"
#include "Transport.h"
#include <algorithm>
#include <deque>
#include <memory>

namespace ft {

class Engine {
public:
    static constexpr int kRingFrames = 32768, kZeroPeriod = 16384;
    enum class State { Stopped, Running, Failed, Gone };
    enum class Pace { Input, Nominal };

    Engine(Transport& t, const AltSetting& playback, const AltSetting& capture) : Engine(t, std::vector<AltSetting>{playback}, std::vector<AltSetting>{capture}) {}
    Engine(Transport&, const std::vector<AltSetting>& playback, const std::vector<AltSetting>& capture, size_t master = 0, Pace = Pace::Input);
    ~Engine();
    Engine(const Engine&) = delete; Engine& operator=(const Engine&) = delete;

    bool start(uint32_t rate);
    void stop();
    State state() const { return state_; }
    uint32_t rate() const { return rate_; }
    int inputs() const { return int(inChannels_); }
    int outputs() const { return int(outChannels_); }

    // Units that can lose their place inside a sample (F0159, F0166): watch the input for it. `hold` keeps both directions silent until the
    // first stretch of input has been found good. A slip ends the engine: state Failed, slipped() true.
    void watchForSlips(bool hold) { watch_ = true; held_ = hold && !in_.empty(); }
    bool slipped() const { return slipped_; }

    // Sample time 0 is the first input frame kept. Both directions share the timeline.
    void write(int64_t sampleTime, int frames, const float* interleaved);     // DAW to unit
    void setGains(const std::vector<float>& perChannel) { gains_ = perChannel; }      // DAW boost, applied before the samples go out
    void read(int64_t sampleTime, int frames, float* interleaved);            // unit to DAW
    int64_t missing(int64_t end);                                             // frames before `end` that have not arrived; 0 also while nothing runs
    void service();                                                           // collect finished packets; also runs on completions
    bool zeroTimestamp(double& sampleTime, double& hostNanos) const;          // false until the first one exists
    int64_t inputPosition() const { return in_.empty() ? played_ : in_[master_].pos; }      // frames received; without inputs, frames played
    int64_t outputPosition();                                                 // next frame the unit will take

    // Good packets of the master input and the frames in them, since start(): what an outside clock really delivers.
    struct Arrived { uint64_t packets = 0, frames = 0; };
    const Arrived& arrived() const { return arrived_; }

    // Loudest sample of each channel since the last call, for units that measure nothing themselves.
    void takePeaks(std::vector<float>& in, std::vector<float>& out) { in = inPeak_; out = outPeak_; std::fill(inPeak_.begin(), inPeak_.end(), 0.f); std::fill(outPeak_.begin(), outPeak_.end(), 0.f); }

    struct Counters { uint64_t gaps = 0, clipped = 0, lateWrites = 0, lateReads = 0, restarts = 0, corrections = 0, lateBy = 0, newest = 0; };      // of the last late read: frames it lacked, host time of the newest packet it saw
    const Counters& counters() const { return counters_; }

private:
    struct Slot { IsoTransfer t; size_t next = 0; std::vector<int64_t> at; std::vector<size_t> offset; };
    struct Stream {
        AltSetting a; size_t first = 0;                  // its first channel in the direction's ring
        std::vector<std::unique_ptr<Slot>> slots; std::deque<Slot*> queue;
        uint64_t next = 0, known = 0; int64_t pos = 0; uint32_t phase = 0;    // next packet to queue, packets counted, frames; what is left of the rate after whole frames
        struct Look { int samples = 0, other = 0, equal = 0, changed[4] = {}; uint8_t last[8][4] = {}, used = 0; } look; int bad = 0;      // slip watch
    };
    void primeAll(); void prime(int leadMs);
    void queueInput(Stream&, Slot&), queueOutput(Stream&, Slot&);
    void collect(Stream&, bool master), collectPlayed(Stream&);
    void inspect(Stream&, const uint8_t* data, int frames);
    void fill(Stream&, Slot&, int64_t from, int64_t to); // copy ring samples into a queued output transfer
    void stamp(double frames, double nanos);
    void fail(UsbStatus);
    int nominalFrames(Stream&) const;                    // of the stream's next packet
    void abortAll();

    Transport& usb_; std::vector<Stream> in_, out_; const size_t master_; size_t inChannels_ = 0, outChannels_ = 0; const Pace pace_;
    const int perMs_; const int64_t lag_;                // 48 ms of packets
    State state_ = State::Stopped; uint32_t rate_ = 0; uint32_t epoch_ = 0; bool servicing_ = false, priming_ = false, late_ = false; int tries_ = 0;
    bool watch_ = false, held_ = false, slipped_ = false;
    double nominal_ = 0; uint64_t inStart_ = 0, outStart_ = 0; int64_t played_ = 0;
    std::vector<int64_t> inCum_;                         // ring of the master's positions per packet
    std::vector<float> inRing_, outRing_, gains_, inPeak_, outPeak_; int64_t written_ = 0;
    double dllTime_ = 0, dllPeriod_ = 0, dllFrames_ = 0; int dllCount_ = 0;
    double zeroSample_ = 0, zeroNanos_ = 0; bool haveZero_ = false;
    Counters counters_; Arrived arrived_; uint64_t newest_ = 0;
};

} // namespace ft
