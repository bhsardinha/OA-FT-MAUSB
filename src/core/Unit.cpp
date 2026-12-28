#include "Unit.h"
#include "Mix.h"
#include <algorithm>
#include <cmath>

namespace ft {

static std::vector<uint8_t> le(uint32_t v, int n) { std::vector<uint8_t> b; for (int i = 0; i < n; i++) b.push_back(uint8_t(v >> (8 * i))); return b; }
static std::vector<uint8_t> levelBytes(double db) { return le(uint16_t(levelFromDb(db, 0)), 2); }
static constexpr double kOff = -200;

Unit::Unit(Transport& t, const Model& m) : usb_(t), model_(m.atSpeed(t.packetsPerSecond() >= 8000)) {
    if (model_.usb1) status_.inputsOff = status_.dawOff = status_.outputsOff = uint16_t(0xff << m.fullSpeed.channels & 0xff);
    for (auto& a : t.configuration().alts) if (a.alt == 1 && a.data.address) (a.data.address & 0x80 ? capIface_ : playIface_) = a.interface;
    if (!m.hasMixer()) { state_.reset(new Mix(Mix::defaults(m))); external_ = m.mode.in[1]; return; }
    const bool a1 = m.control == ControlStyle::Audio1Units;
    auto fixed = [&](Setup s, std::vector<uint8_t> v) { values_[add(s)].want = v; };
    if (a1) for (uint16_t unit : {8, 9}) for (int c = 1; c <= 6; c++) fixed({0x21, 1, uint16_t(0x200 | c), uint16_t(unit << 8), 2}, le(0, 2));      // F0069
    mix_ = values_.size();
    for (int i = 0; i < m.mixerInputs; i++) for (int o = 0; o < m.mixerOutputs; o++) add({0x21, 1, m.nodeValue(i, o), m.unitIndex(m.mixerUnit), 2});
    send_ = values_.size();
    for (int i = 0; i < m.sendInputs; i++)
        add(a1 ? Setup{0x21, 1, m.nodeValue(i, m.mixerOutputs), m.unitIndex(m.mixerUnit), 2} : Setup{0x21, 1, uint16_t(0x100 + i), m.unitIndex(m.sendUnit), 2});
    return_ = values_.size();
    if (a1) for (int c = 1; c <= 4; c++) add({0x21, 1, uint16_t(0x200 | c), m.unitIndex(m.returnsUnit), 2});
    effect_ = values_.size();                                                                       // program, duration, feedback, volume (F0068)
    const uint16_t fx = m.unitIndex(m.effectsUnit);
    if (a1) { add({0x21, 1, 0x0100, fx, 1}); add({0x21, 1, 0x0300, fx, 2}); add({0x21, 1, 0x0400, fx, 1}); add({0x21, 1, 0x0200, fx, 1}); }
    else    { add({0x21, 1, 0x0200, fx, 1}); add({0x21, 1, 0x0400, fx, 2}); add({0x21, 1, 0x0500, fx, 1}); add({0x21, 1, 0x0300, fx, 1}); }
    if (m.regHostControl != kNone) fixed({0x21, 3, uint16_t(m.regHostControl), 0x2001, 1}, {2});    // what the official helper sends at start
    front_ = values_.size();                                                                        // Multi position, Multi table, knob, transport table (F0088)
    for (auto& r : {std::make_pair(m.regButtonPosition, 1), std::make_pair(m.regButtonTable, 16), std::make_pair(m.regMasterKnob, 1), std::make_pair(m.regTransportTable, 10)})
        if (r.first != kNone) add({0x21, 3, uint16_t(r.first), 0x2001, uint16_t(r.second)});
    setFrontPanel(FrontPanel());
    state_.reset(new Mix(Mix::defaults(m))); resetMix();
}

const Mix& Unit::mix() const { return *state_; }

void Unit::setMix(const Mix& x) {
    if (!model_.hasMixer()) { *state_ = x; state_->clamp(model_); gains_ = plainGains(); Guard g(usb_.lock); if (engine_) engine_->setGains(gains_); return; }
    *state_ = x; state_->clamp(model_); state_->apply(*this); gains_ = state_->dawGains(model_);
    Guard g(usb_.lock); if (engine_) engine_->setGains(gains_);
}

void Unit::setFrontPanel(const FrontPanel& f) {
    if (!model_.knobPairs()) return;
    auto table = [](const FrontPanel::Key* k, int n) { std::vector<uint8_t> b; for (int i = 0; i < n; i++) { b.push_back(k[i].modifiers); b.push_back(k[i].code); } return b; };
    const auto multi = table(f.multi, FrontPanel::kSteps);
    if (multi != values_[front_ + 1].want) values_[front_].sent.clear();                            // a new sequence starts at its first step
    put(front_, {0}); put(front_ + 1, multi); put(front_ + 2, {uint8_t(f.knob & ((1 << model_.knobPairs()) - 1))});
    if (model_.regTransportTable != kNone) put(front_ + 3, table(f.transport, FrontPanel::kTransport));
}

size_t Unit::add(Setup s) { values_.push_back({s, {}, {}}); return values_.size() - 1; }

bool Unit::flush(Value& v) {
    if (v.want == v.sent) return true;
    Reply r = usb_.control(v.s, v.want);
    if (r.status == UsbStatus::Ok) { v.sent = v.want; return true; }
    v.sent.clear(); return false;                                                                   // we no longer know what it holds
}

void Unit::put(size_t i, std::vector<uint8_t> b) { values_[i].want = std::move(b); if (attached_) flush(values_[i]); }

void Unit::flushAll() {
    int failures = 0;
    for (auto& v : values_) if (!flush(v) && ++failures >= 3) return;                               // the unit is not answering: try again later
}

int Unit::pending() const { int n = 0; for (auto& v : values_) n += v.want != v.sent; return n; }

void Unit::setMix(int i, int o, double db) { if (i >= 0 && i < model_.mixerInputs && o >= 0 && o < model_.mixerOutputs) put(mix_ + size_t(i * model_.mixerOutputs + o), levelBytes(db)); }
void Unit::setSend(int i, double db) { if (i >= 0 && i < model_.sendInputs) put(send_ + size_t(i), levelBytes(db)); }
void Unit::setReturn(int o, double db) {
    if (model_.returnsUnit) { if (o >= 0 && o < 4) put(return_ + size_t(o), levelBytes(db)); }
    else { setMix(model_.sourceOfReturn(o & 1), o, db); setMix(model_.sourceOfReturn(1 - (o & 1)), o, kOff); }
}
void Unit::setEffect(uint8_t program, double volume, double duration, double feedback) {
    if (!model_.hasMixer()) return;
    const bool a1 = model_.control == ControlStyle::Audio1Units; auto unit = [](double v) { return std::max(0.0, std::min(1.0, v)); };
    const double byte = a1 ? 127 : 255, word = a1 ? 32512 : 65535;                                  // F0070, F0101
    put(effect_, {program}); put(effect_ + 1, le(uint32_t(unit(duration) * word), 2));
    put(effect_ + 2, {uint8_t(unit(feedback) * byte)}); put(effect_ + 3, {uint8_t(unit(volume) * byte)});
}
void Unit::resetMix() {
    for (int i = 0; i < model_.mixerInputs; i++) for (int o = 0; o < model_.mixerOutputs; o++) setMix(i, o, o < model_.dawChannels && i == model_.sourceOfDaw(o) ? 0 : kOff);
    for (int i = 0; i < model_.sendInputs; i++) setSend(i, kOff);
    if (model_.returnsUnit) for (int o = 0; o < 4; o++) setReturn(o, kOff);
    setEffect(0, 0.25, 0.25, 0.25);
}

// ---------------------------------------------------------------- streaming and clock

UsbStatus Unit::attach(uint32_t rate, bool start) {
    rate_ = rate; sent_ = Setting(); for (auto& v : values_) v.sent.clear();
    if (model_.isPlain() && !model_.mode.fits(rate_)) rate_ = rate_ % 44100 ? 48000 : 44100;
    attached_ = true; flushAll(); untouched_ = false;                                                // after the Mac slept a plain unit is started afresh by the next stream
    if (start) return startStream();
    if (usb_.taken) { usb_.taken = false; held_ = untouched_ = true; }                               // by the driver, before it showed the unit
    return model_.isPlain() && !held_ ? take() : UsbStatus::Ok;                                      // at once, as M-Audio's kext does first of all (R15-pro.md): else macOS shows it twice, and its MIDI port is missing
}

UsbStatus Unit::take() { const UsbStatus st = usb_.reset(model_.plain.configuration); held_ = untouched_ = st == UsbStatus::Ok; return st; }

void Unit::detach() { attached_ = held_ = untouched_ = false; stopStream(); }

UsbStatus Unit::startStream() { streaming_ = true; return stream(); }

void Unit::stopStream() {
    if (!streaming_) return;
    streaming_ = false; { Guard g(usb_.lock); engine_.reset(); }
    if (model_.isPlain()) return;                                                                    // the settings stay: through setting 0 the next start slips or fails (F0165)
    for (uint8_t i : {playIface_, capIface_}) usb_.control({1, 0x0b, 0, i, 0});
}

// Stereo interfaces switched on one by one (F0135-F0137). The unit is started afresh when anything about the streams changes, or after a slip: only then
// does it reliably begin at the start of a sample (F0159, F0164). Starting again as before leaves its settings alone.
UsbStatus Unit::streamPlain() {
    const StreamMode& m = model_.mode; const auto& p = model_.plain;
    { Guard g(usb_.lock); 
      if (engine_ && engine_->slipped()) { sent_ = Setting(); slips_ = engine_->arrived().packets < uint64_t(usb_.packetsPerSecond()) * 10 ? slips_ + 1 : 1; } else slips_ = 0;
      engine_.reset(); }
    const bool afresh = sent_.rate != rate_ || !(sent_.mode == m);
    if (afresh) { sent_ = Setting(); const UsbStatus st = untouched_ ? UsbStatus::Ok : take(); untouched_ = false; if (st != UsbStatus::Ok) return st; }
    UsbConfiguration c = usb_.configuration(); model_.prepare(c); std::vector<AltSetting> out, in;
    for (int way = 0; way < 2; way++) for (int k = 0; k < 2; k++) if (m.ac3 ? !way && k : way ? m.in[k] : m.out[k]) {
        const AltSetting* a = Model::plainSetting(c, way ? p.in[k] : p.out[k], !way, m, rate_); if (!a) return UsbStatus::Stall;
        (way ? in : out).push_back(*a);
    }
    // Output, input, output, input. The bus time seems to be given out in the order the interfaces are switched on, and behind a high-speed hub (every port of many Macs) the rest of a packet
    // over 188 bytes was damaged with M-Audio's order (outputs first: 24-bit) and with the inputs first (16-bit at 48 kHz). Taking turns was clean in every mode tried (F0192; macOS 10.13.6).
    // macOS reports nothing of the damage.
    std::vector<const AltSetting*> turns; for (size_t k = 0; k < 2; k++) for (auto* v : {&out, &in}) if (k < v->size()) turns.push_back(&(*v)[k]);
    if (afresh) for (auto* t : turns) { const AltSetting& a = *t;
        UsbStatus st = usb_.control({1, 0x0b, a.alt, a.interface, 0}).status;
        if (st == UsbStatus::Ok) st = usb_.control({0x22, 1, 0x0100, a.data.address, 3}, le(rate_, 3)).status;        // inputs too, as M-Audio (F0180)
        if (st != UsbStatus::Ok) return st;
    }
    sent_ = {m, rate_};
    Guard g(usb_.lock); engine_.reset(new Engine(usb_, out, in, external_ ? in.size() - 1 : 0, external_ ? Engine::Pace::Input : Engine::Pace::Nominal)); streams_++; seen_ = Engine::Arrived(); heard_ = 0;      // S/PDIF, the last input, is the clock; else the Mac is
    gains_ = plainGains(); engine_->setGains(gains_);
    if (slips_ < 3) engine_->watchForSlips(true);                                                    // three fresh starts did not help: it is the sound, not a slip. Play on
    return engine_->start(rate_) ? UsbStatus::Ok : UsbStatus::Stall;
}

std::vector<float> Unit::plainGains() const {
    std::vector<float> g; if (model_.mode.ac3) return g;
    for (int c = 0; c < model_.streamOutputs(); c++) {
        const auto& o = state_->mixes[size_t(model_.outputPair(c / 2))]; const double db = c % 2 ? o.trimR : o.trimL;
        g.push_back((c % 2 ? o.muteR : o.muteL) || db <= -127.99 ? 0.f : float(std::pow(10, db / 20)));
    }
    return g;
}

UsbStatus Unit::setMode(const StreamMode& m) {
    if (!model_.isPlain() || !m.fits(44100)) return UsbStatus::Stall;
    if (!m.fits(rate_)) rate_ = rate_ % 44100 ? 48000 : 44100;
    model_.mode = m; external_ = m.in[1] && !m.ac3; status_.locked = !external_;
    return streaming_ ? stream() : UsbStatus::Ok;
}

// The size of the arriving packets gives the rate, as in M-Audio's driver; a new one counts once two looks running agree (F0172).
uint32_t Unit::arriving() {
    Engine::Arrived a; { Guard g(usb_.lock); if (!engine_) return 0; a = engine_->arrived(); }
    const uint64_t packets = a.packets - seen_.packets, frames = a.frames - seen_.frames; if (packets < uint64_t(usb_.packetsPerSecond() / 25)) return 0;     // 40 ms at least
    seen_ = a; const double hz = double(frames) / double(packets) * usb_.packetsPerSecond(); uint32_t now = 0;
    for (uint32_t r : {44100u, 48000u, 88200u, 96000u}) if (std::fabs(hz - r) < r * 0.02) now = r;
    const uint32_t before = heard_; heard_ = now; return now == before ? now : 0;
}

UsbStatus Unit::stream() {                                                                          // F0065; C-series F0050
    if (model_.isPlain()) return streamPlain();
    { Guard g(usb_.lock); engine_.reset(); }
    const bool a1 = model_.control == ControlStyle::Audio1Units; const uint16_t alt = external_ && model_.clockSelect == ClockSelect::CaptureAlt2 ? 2 : 1;
    const AltSetting *p = usb_.configuration().find(playIface_, 1), *c = usb_.configuration().find(capIface_, uint8_t(alt));
    if (!p || !c) return UsbStatus::NoDevice;
    std::vector<std::pair<Setup, std::vector<uint8_t>>> steps = {{{1, 0x0b, 0, playIface_, 0}, {}}, {{1, 0x0b, 0, capIface_, 0}, {}}};
    if (!a1) { steps.push_back({{0x21, 1, 0x0100, 0x8001, 1}, {uint8_t(external_ ? 2 : 1)}}); steps.push_back({{0x21, 1, 0x0100, 0x8101, 4}, le(rate_, 4)}); }
    steps.push_back({{1, 0x0b, 1, playIface_, 0}, {}}); steps.push_back({{1, 0x0b, alt, capIface_, 0}, {}});
    if (a1) for (uint8_t ep : {p->data.address, c->data.address}) steps.push_back({{0x22, 1, 0x0100, ep, 3}, le(rate_, 3)});
    for (auto& s : steps) {
        UsbStatus st = UsbStatus::Ok;
        for (int attempt = 0; attempt < 3; attempt++) { st = usb_.control(s.first, s.second).status; if (st == UsbStatus::Ok || st == UsbStatus::NoDevice) break; }
        if (st != UsbStatus::Ok) return st;
    }
    Guard g(usb_.lock); engine_.reset(new Engine(usb_, *p, *c)); streams_++; engine_->setGains(gains_);
    return engine_->start(rate_) ? UsbStatus::Ok : UsbStatus::Stall;
}

// Without a stream the choice is kept and sent when one starts: the 8R takes a rate only on an active endpoint.
UsbStatus Unit::setRate(uint32_t r) { if (r > model_.maxRate() || (model_.isPlain() && !model_.mode.fits(r))) return UsbStatus::Stall; rate_ = r; return streaming_ ? stream() : UsbStatus::Ok; }
UsbStatus Unit::setExternalClock(bool e) { if (e && model_.clockSelect == ClockSelect::None) return UsbStatus::Stall; external_ = e; status_.locked = !e; return streaming_ ? stream() : UsbStatus::Ok; }

Reply Unit::get(uint8_t request, uint16_t value, uint16_t index, uint16_t length) {
    Reply r = usb_.control({0xa1, request, value, index, length});
    if (r.status == UsbStatus::Ok && r.data.size() < length) r.status = UsbStatus::Stall;
    return r;
}

const Unit::Status& Unit::poll() {
    if (pending()) flushAll();
    auto restartFailed = [&] { bool failed; { Guard g(usb_.lock); failed = engine_ && engine_->state() == Engine::State::Failed; } if (failed) stream(); };
    if (model_.isPlain()) {
        status_.external = external_; const uint32_t seen = external_ && streaming_ ? arriving() : rate_;
        if (seen || !status_.unitRate) status_.unitRate = seen ? seen : rate_;
        { Guard g(usb_.lock); if (engine_) engine_->takePeaks(status_.inputs, status_.outputs); else { status_.inputs.assign(size_t(model_.streamInputs()), 0.f); status_.outputs.assign(size_t(model_.streamOutputs()), 0.f); } }
        status_.reachable = true;
        status_.locked = !external_ || !streaming_ || heard_ == rate_;
        if (followRate && streaming_ && external_ && seen && seen != rate_ && model_.mode.fits(seen)) { rate_ = seen; stream(); }
        status_.rate = rate_; restartFailed(); return status_;
    }
    if (!model_.statusBytes) { status_.rate = status_.unitRate = rate_; restartFailed(); return status_; }   // USB 1.1: the unit is not asked
    const bool a1 = model_.control == ControlStyle::Audio1Units;
    Reply b = a1 ? get(0x85, 0x0100, 0x0504, model_.statusBytes) : get(3, uint16_t(model_.regMeters), 0x2001, model_.statusBytes);
    status_.reachable = b.status == UsbStatus::Ok; if (!status_.reachable) return status_;
    size_t w = 0; auto words = [&](std::vector<float>& v, int n) { v.clear(); for (int i = 0; i < n; i++) v.push_back(float(std::fabs(int16_t(le16(&b.data[2 * w++])) / 32768.0))); };
    words(status_.inputs, model_.hardwareInputs); words(status_.daw, model_.dawChannels); words(status_.outputs, model_.hardwareOutputs);
    if (!a1) w++; words(status_.fxReturn, 2);                                                        // F0071, F0091 (after the effect-bus word), F0093
    uint32_t seen = rate_; bool lock = true;
    auto power = [&](Power p) {
        status_.power = p; const bool limited = p != Power::Adapter;
        status_.inputsOff = limited ? model_.busInputsOff : 0; status_.outputsOff = limited ? model_.busOutputsOff : 0;
    };
    if (model_.regPowerMode != kNone) { Reply p = get(3, uint16_t(model_.regPowerMode), 0x2001, 1); if (p.status == UsbStatus::Ok) power(p.data[0] ? Power::Bus : Power::Adapter); }     // C600, F0100
    if (a1) {
        static const uint32_t rates[] = {44100, 48000, 88200, 96000}; uint16_t s = le16(&b.data[52]);                     // F0009, F0010
        seen = rates[s >> 8 & 3]; lock = !(s & 0x1000);
        if (external_ && !streaming_) seen = rate_;                         // it hears of the S/PDIF choice only with the stream (stream()): this is still its own clock's rate
        if (model_.busInputsOff) power(s & 1 ? Power::Bus : s & 2 ? Power::Restart : Power::Adapter);                    // F0112, F0113
    } else if (external_) {
        Reply v = get(1, 0x0200, 0x8201, 1), r = get(1, 0x0100, 0x8201, 4);                                              // F0089
        lock = v.status == UsbStatus::Ok && v.data[0] && r.status == UsbStatus::Ok;
        seen = lock ? le24(r.data.data()) : model_.noLockRate;
    }
    status_.external = external_; status_.locked = !external_ || lock;
    status_.unitRate = seen;
    if (followRate && streaming_ && external_ && seen != rate_ && (seen == 44100 || seen == 48000 || seen == 88200 || seen == 96000)) { rate_ = seen; stream(); }
    status_.rate = rate_;
    restartFailed();
    return status_;
}

} // namespace ft
