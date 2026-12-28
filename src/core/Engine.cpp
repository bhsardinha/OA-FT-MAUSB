#include "Engine.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace ft {

// Input transfers of 1 ms, as M-Audio's 2018 driver (F0144); its older ones, the Pro's and the 8R's included, use 2. macOS shows a packet only when its whole transfer is done (F0182):
// with 2 ms some reads came too early on the real Pro.
static constexpr int kInMs = 1, kOutMs = 4, kLagMs = 48;
static constexpr int kQueueMs[] = {40, 100};             // by Pace: M-Audio's 40 ms linked, 100 ms adaptive (AsyncLinkedRead/Write::Start, AdaptiveRead/Write::Start)
static constexpr int kLeadMs = 40;                       // from now to the first packet: M-Audio's own on macOS 10.11 and later (F0144); its older drivers used 10
static constexpr int kSkipMs[] = {10, 0};                // by Pace: output starts this long after input (F0061; adaptive: both on the same frame)
static constexpr int kTries = 3;                         // starts refused as too late before giving up, each with twice the lead
static constexpr int kCumRing = 8192;                    // packets; must exceed lag + queue

static constexpr int kLook = 2048;                        // samples per channel the slip watch judges at a time; two bad stretches running make a slip

static inline int64_t mod(int64_t a, int64_t n) { int64_t r = a % n; return r < 0 ? r + n : r; }

Engine::Engine(Transport& t, const std::vector<AltSetting>& p, const std::vector<AltSetting>& c, size_t master, Pace pace)
    : usb_(t), master_(master), pace_(pace), perMs_(t.packetsPerSecond() / 1000), lag_(kLagMs * perMs_), inCum_(size_t(kCumRing)) {
    auto make = [&](std::vector<Stream>& v, const std::vector<AltSetting>& settings, int ms, size_t& channels) {
        for (auto& a : settings) {
            v.emplace_back(); Stream& st = v.back(); st.a = a; st.first = channels; channels += a.channels;
            for (int i = 0; i < kQueueMs[int(pace_)] / ms; i++) {
                st.slots.emplace_back(new Slot); Slot& s = *st.slots.back(); size_t n = size_t(ms * perMs_);
                s.t.endpoint = a.data.address; s.t.packets.resize(n); s.at.resize(n + 1); s.offset.resize(n + 1);
                s.t.buffer = usb_.allocate(n * a.data.maxPacket, a.data.address);
            }
        }
    };
    make(in_, c, kInMs, inChannels_); make(out_, p, kOutMs, outChannels_);
    inPeak_.resize(inChannels_); outPeak_.resize(outChannels_);
    inRing_.resize(size_t(kRingFrames) * inChannels_); outRing_.resize(size_t(kRingFrames) * outChannels_);
}

Engine::~Engine() { stop(); for (auto* v : {&in_, &out_}) for (auto& st : *v) for (auto& s : st.slots) if (s->t.buffer) usb_.release(s->t.buffer); }

bool Engine::start(uint32_t rate) {
    if (in_.empty() && out_.empty()) return false;
    for (auto* v : {&in_, &out_}) for (auto& st : *v) for (auto& s : st.slots) if (!s->t.buffer) return false;
    stop(); rate_ = rate; nominal_ = double(rate) / usb_.packetsPerSecond(); state_ = State::Running; tries_ = 0; slipped_ = false; arrived_ = Arrived(); primeAll();
    return state_ == State::Running;
}

void Engine::primeAll() {
    priming_ = true;
    do prime(kLeadMs << tries_); while (late_ && state_ == State::Running);
    priming_ = false;
}

void Engine::prime(int leadMs) {
    epoch_++; late_ = false; played_ = 0; written_ = 0; haveZero_ = false; dllCount_ = 0;
    std::fill(inRing_.begin(), inRing_.end(), 0.f); std::fill(outRing_.begin(), outRing_.end(), 0.f);
    inStart_ = (usb_.frameNow() / uint64_t(perMs_) + 1 + uint64_t(leadMs)) * uint64_t(perMs_);      // whole milliseconds: IOUSBLib counts in them
    const int skip = kSkipMs[int(pace_)]; outStart_ = inStart_ + uint64_t(skip * perMs_);
    for (auto* v : {&in_, &out_}) for (auto& st : *v) { st.queue.clear(); st.known = 0; st.phase = 0; st.look = Stream::Look(); st.bad = 0; }
    for (auto& st : in_) { st.next = inStart_; st.pos = 0; }
    for (auto& st : out_) { st.next = outStart_; st.pos = int64_t(std::lround(nominal_ * skip * perMs_)); if (pace_ == Pace::Nominal) st.phase = uint32_t(usb_.packetsPerSecond() - 1); }      // the longer packet comes first: 45, then nine of 44
    const uint32_t mine = epoch_;                                            // a failure inside ends this attempt
    auto queueAll = [&](std::vector<Stream>& v, void (Engine::*one)(Stream&, Slot&)) {
        const size_t n = v.empty() ? 0 : v[0].slots.size();
        for (size_t i = 0; i < n; i++) for (auto& st : v) if (epoch_ == mine && state_ == State::Running) (this->*one)(st, *st.slots[i]);
    };
    queueAll(in_, &Engine::queueInput); queueAll(out_, &Engine::queueOutput);
}

int Engine::nominalFrames(Stream& st) const { const uint32_t pps = uint32_t(usb_.packetsPerSecond()); st.phase += rate_; const uint32_t n = st.phase / pps; st.phase -= n * pps; return int(n); }

void Engine::abortAll() { for (auto* v : {&in_, &out_}) for (auto& st : *v) usb_.abort(st.a.data.address); }

void Engine::stop() {
    if (state_ == State::Stopped) return;
    bool gone = state_ == State::Gone;
    state_ = State::Stopped; epoch_++;                                       // completions of the old epoch are ignored
    if (!gone) abortAll();
    for (auto* v : {&in_, &out_}) for (auto& st : *v) st.queue.clear();
    if (gone) state_ = State::Gone;
}

void Engine::fail(UsbStatus s) {
    if (state_ != State::Running) return;
    if (s == UsbStatus::NoDevice) { state_ = State::Gone; epoch_++; return; }
    if (s == UsbStatus::TooLate) {                                           // we were held up: start every stream again
        counters_.restarts++; epoch_++; late_ = true; abortAll();
        if (++tries_ >= kTries) state_ = State::Failed;                      // the next poll of the unit tries again (Unit::poll)
        else if (!priming_) primeAll();                                      // from inside primeAll: its own loop goes on
        return;
    }
    state_ = State::Failed; epoch_++; abortAll();
}

// ---------------------------------------------------------------- input

void Engine::queueInput(Stream& st, Slot& s) {
    s.next = 0; s.t.firstPacket = st.next; st.next += s.t.packets.size();
    for (auto& p : s.t.packets) { p = IsoPacket(); p.requested = st.a.data.maxPacket; }
    uint32_t epoch = epoch_; Slot* slot = &s; Stream* stream = &st;
    s.t.completed = [this, epoch, stream, slot](IsoTransfer&, UsbStatus r) {
        if (epoch != epoch_) return;
        if (r != UsbStatus::Ok) { fail(r); return; }
        service(); if (epoch != epoch_) return;
        if (!stream->queue.empty() && stream->queue.front() == slot) stream->queue.pop_front();
        queueInput(*stream, *slot);
    };
    st.queue.push_back(&s);
    UsbStatus r = usb_.submit(s.t); if (r != UsbStatus::Ok) fail(r);
}

void Engine::service() {
    if (servicing_ || state_ != State::Running) return;
    servicing_ = true;
    for (size_t i = 0; i < in_.size(); i++) collect(in_[i], i == master_);
    if (in_.empty()) collectPlayed(out_[0]);
    servicing_ = false;
    if (slipped_ && state_ == State::Running) fail(UsbStatus::Stall);
}

void Engine::collect(Stream& st, bool master) {
    const size_t ch = st.a.channels, width = st.a.bytesPerSample, frame = ch * width;
    const int least = int(nominal_) - (rate_ % uint32_t(usb_.packetsPerSecond()) ? 0 : 1);        // the unit sends one more or one less now and then
    for (Slot* s : st.queue) {
        usb_.update(s->t);
        for (; s->next < s->t.packets.size() && s->t.packets[s->next].done; s->next++) {
            const IsoPacket& p = s->t.packets[s->next]; const uint8_t* d = s->t.buffer + s->next * st.a.data.maxPacket;
            if (master) inCum_[size_t(st.known % kCumRing)] = st.pos;
            int n = int(p.actual / frame); bool good = p.status == UsbStatus::Ok && n > 0;
            const int plain = nominalFrames(st);
            if (!good) { n = plain; counters_.gaps++; }                      // a hole is nominal-size silence (F0016)
            else if (watch_) inspect(st, d, n);
            int real = n; if (pace_ == Pace::Nominal && good && n < least) { n = int(nominal_); counters_.gaps++; }      // a short one is filled up (AdaptiveRead::CopyInputFrames 0x5d18)
            if (master && good) { arrived_.packets++; arrived_.frames += uint64_t(n); }
            const bool sound = good && !held_ && !slipped_;
            for (int f = 0; f < n; f++) {
                float* o = &inRing_[size_t(mod(st.pos + f, kRingFrames)) * inChannels_ + st.first];
                for (size_t c = 0; c < ch; c++) {
                    if (!sound || f >= real) { o[c] = 0; continue; }
                    const uint8_t* b = d + size_t(f) * frame + c * width; uint32_t v = 0;
                    for (size_t k = 0; k < width; k++) v |= uint32_t(b[st.a.bigEndian ? width - 1 - k : k]) << (8 * (k + 4 - width));
                    o[c] = float(int32_t(v) * (1.0 / 2147483648.0)); float& p2 = inPeak_[st.first + c]; p2 = std::max(p2, std::fabs(o[c]));
                }
            }
            if (master) newest_ = p.hostTime;
            st.pos += n; st.known++; tries_ = 0;                             // packets arrive: this start worked
            if (master && st.known % uint64_t(perMs_) == 0 && good) stamp(double(st.pos), double(p.hostTime));
        }
        if (s->next < s->t.packets.size()) break;
    }
}

// Without inputs the outputs' own packets tell the time.
void Engine::collectPlayed(Stream& st) {
    for (Slot* s : st.queue) {
        usb_.update(s->t);
        for (; s->next < s->t.packets.size() && s->t.packets[s->next].done; s->next++) { played_ = s->at[s->next + 1]; tries_ = 0; stamp(double(played_), double(s->t.packets[s->next].hostTime)); }
        if (s->next < s->t.packets.size()) break;
    }
}

// Has the unit lost its place inside a sample? Two signs (F0166, tools/pro-probe/slip.py): one byte repeated over nearly every sample that is not
// plain 0 or -1, or a higher byte changing clearly more often than the lowest. Sound cannot do either,
// but for one case: 16-bit sound in a 24-bit stream (a CD player on S/PDIF) leaves the low bits at 0, so there the second sign says nothing. A slipped
// converter always has something in them.
void Engine::inspect(Stream& st, const uint8_t* d, int frames) {
    auto& k = st.look; const int width = st.a.bytesPerSample, ch = st.a.channels, low = st.a.bigEndian ? width - 1 : 0;
    for (int f = 0; f < frames; f++) for (int c = 0; c < ch; c++, d += width) {
        bool equal = true; for (int i = 1; i < width; i++) equal = equal && d[i] == d[0];
        const bool other = !(equal && (d[0] == 0 || d[0] == 0xff)); k.samples++; k.other += other; k.equal += other && equal;
        for (int i = 0; i < width; i++) { k.changed[i] += d[i] != k.last[c][i]; k.last[c][i] = d[i]; }
        k.used |= d[low];
    }
    if (k.samples < kLook * ch) return;
    bool bad = k.other * 50 > k.samples && k.equal * 10 > k.other * 9;
    if (k.used & 0x0f) for (int i = 0; i < width; i++) bad = bad || (k.changed[i] - k.changed[low]) * 4 > k.samples;
    k.samples = k.other = k.equal = 0; k.used = 0; std::fill(std::begin(k.changed), std::end(k.changed), 0);
    st.bad = bad ? st.bad + 1 : 0; if (st.bad >= 2) slipped_ = true;
    if (!held_ || bad) return;
    held_ = false; for (auto& o : out_) for (Slot* s : o.queue) fill(o, *s, s->at.front(), std::min(s->at.back(), written_));      // what was written meanwhile and is still to come
}

// A second-order delay-locked loop over one packet time per millisecond: follows the unit's clock, smooths arrival jitter.
void Engine::stamp(double frames, double nanos) {
    if (dllCount_++ == 0) { dllTime_ = nanos; dllPeriod_ = 1e9 / rate_; dllFrames_ = frames; return; }
    double step = frames - dllFrames_; if (step <= 0) return;
    double predicted = dllTime_ + step * dllPeriod_, before = dllTime_, e = nanos - predicted;
    double hz = dllCount_ < 500 ? 4.0 : 0.5, w = 2 * M_PI * hz * step / rate_;
    double t = predicted + std::sqrt(2.0) * w * e;
    dllPeriod_ += w * w * e / step;
    double crossing = std::floor(frames / kZeroPeriod) * kZeroPeriod;
    if (crossing > dllFrames_ || !haveZero_) {
        double s = haveZero_ ? crossing : 0, h = haveZero_ ? before + (s - dllFrames_) / step * (t - before) : t - frames * dllPeriod_;
        if (haveZero_ || dllCount_ > 20) { zeroSample_ = s; zeroNanos_ = h; haveZero_ = true; }
    }
    dllTime_ = t; dllFrames_ = frames;
}

bool Engine::zeroTimestamp(double& s, double& h) const { if (!haveZero_) return false; s = zeroSample_; h = zeroNanos_; return true; }

int64_t Engine::missing(int64_t end) {
    service(); int64_t m = 0; if (state_ == State::Running) for (auto& st : in_) m = std::max(m, end - st.pos); return m;
}

void Engine::read(int64_t at, int frames, float* out) {
    service(); const size_t ch = inChannels_; int64_t late = 0; std::memset(out, 0, size_t(frames) * ch * sizeof(float));
    for (auto& st : in_) for (int f = 0; f < frames; f++) {
        int64_t t = at + f;
        if (t < 0 || t >= st.pos || t < st.pos - kRingFrames) { if (t >= 0) late++; }
        else std::memcpy(out + size_t(f) * ch + st.first, &inRing_[size_t(mod(t, kRingFrames)) * ch + st.first], st.a.channels * sizeof(float));
    }
    if (late) { counters_.lateReads++; counters_.lateBy = uint64_t(late); counters_.newest = newest_; }
}

// ---------------------------------------------------------------- output

// Pace::Input: output packet n carries as many frames as input packet n - lag did (F0062). `want` is where the output should be if it had followed
// the input from the start; a difference is repaid one frame per packet. Without inputs: the nominal rate.
void Engine::queueOutput(Stream& st, Slot& s) {
    service(); if (state_ != State::Running) return;
    const size_t frame = size_t(st.a.channels) * st.a.bytesPerSample; const int most = int(st.a.data.maxPacket / frame);
    s.next = 0; s.t.firstPacket = st.next; size_t offset = 0; const int64_t lead = std::lround(nominal_ * double(lag_)); const uint64_t known = in_.empty() ? 0 : in_[master_].known;
    for (size_t i = 0; i < s.t.packets.size(); i++, st.next++) {
        int64_t k = int64_t(st.next - inStart_) - lag_;                      // input packet to copy
        int n = nominalFrames(st);
        if (pace_ == Pace::Input && k >= 0 && uint64_t(k) + 1 < known) {
            int64_t a = inCum_[size_t(k % kCumRing)], b = inCum_[size_t((k + 1) % kCumRing)], error = a + lead - st.pos;
            n = int(b - a);
            if (error > 0 && n < most) { n++; counters_.corrections++; } else if (error < 0 && n > 0) { n--; counters_.corrections++; }
        }
        n = std::min(n, most);
        s.at[i] = st.pos; s.offset[i] = offset; s.t.packets[i] = IsoPacket(); s.t.packets[i].requested = uint16_t(size_t(n) * frame);
        st.pos += n; offset += size_t(n) * frame;
    }
    s.at.back() = st.pos; s.offset.back() = offset;
    std::memset(s.t.buffer, 0, offset); fill(st, s, s.at.front(), std::min(s.at.back(), written_));
    uint32_t epoch = epoch_; Slot* slot = &s; Stream* stream = &st;
    s.t.completed = [this, epoch, stream, slot](IsoTransfer&, UsbStatus r) {
        if (epoch != epoch_) return;
        if (r != UsbStatus::Ok) { fail(r); return; }
        service(); if (epoch != epoch_) return;
        for (int64_t t = slot->at.front(); t < slot->at.back(); t++)         // played: silence unless written again
            std::memset(&outRing_[size_t(mod(t, kRingFrames)) * outChannels_ + stream->first], 0, stream->a.channels * sizeof(float));
        if (!stream->queue.empty() && stream->queue.front() == slot) stream->queue.pop_front();
        queueOutput(*stream, *slot);
    };
    st.queue.push_back(&s);
    UsbStatus r = usb_.submit(s.t); if (r != UsbStatus::Ok) fail(r);
}

void Engine::fill(Stream& st, Slot& s, int64_t from, int64_t to) {
    if (held_) return;
    from = std::max(from, s.at.front()); to = std::min(to, s.at.back()); if (from >= to) return;
    const size_t ch = st.a.channels, width = st.a.bytesPerSample; uint8_t* d = s.t.buffer + size_t(from - s.at.front()) * ch * width;
    for (int64_t t = from; t < to; t++) {
        const float* in = &outRing_[size_t(mod(t, kRingFrames)) * outChannels_ + st.first];
        for (size_t c = 0; c < ch; c++, d += width) {
            // The inverse of the input's scale, so whole samples pass unchanged: files play bit for bit, encoded sound survives.
            const double full = width == 2 ? 32768.0 : 8388608.0, v = std::max(-full, std::min(full - 1, double(in[c]) * full));
            const uint32_t q = uint32_t(int32_t(std::lrint(v))) << (width == 2 ? 16 : 8);
            for (size_t k = 0; k < width; k++) d[st.a.bigEndian ? width - 1 - k : k] = uint8_t(q >> (8 * (k + 4 - width)));
        }
    }
}

int64_t Engine::outputPosition() {
    if (state_ != State::Running || out_.empty() || out_[0].queue.empty()) return 0;
    uint64_t now = usb_.frameNow();
    for (Slot* s : out_[0].queue) {
        if (now < s->t.firstPacket) return s->at.front();
        uint64_t i = now - s->t.firstPacket; if (i < s->t.packets.size()) return s->at[size_t(i)];
    }
    return out_[0].pos;
}

void Engine::write(int64_t at, int frames, const float* in) {
    if (state_ != State::Running || frames <= 0 || out_.empty()) return;
    const size_t ch = outChannels_;
    if (usb_.frameNow() >= outStart_ && at < outputPosition()) counters_.lateWrites++;     // before that nothing plays yet
    for (int f = 0; f < frames; f++) {
        float* o = &outRing_[size_t(mod(at + f, kRingFrames)) * ch]; std::memcpy(o, in + size_t(f) * ch, ch * sizeof(float));
        for (size_t c = 0; c < gains_.size() && c < ch; c++) if (gains_[c] != 1.f) { o[c] *= gains_[c]; if (std::fabs(o[c]) > 1.f) counters_.clipped++; }
        for (size_t c = 0; c < ch; c++) outPeak_[c] = std::max(outPeak_[c], std::fabs(o[c]));
    }
    written_ = std::max(written_, at + frames);
    for (auto& st : out_) for (Slot* s : st.queue) fill(st, *s, at, at + frames);
}

} // namespace ft
