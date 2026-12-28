#include "DeviceModel.h"
#include "Descriptors.inc"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace ft { namespace emu {

// A write must have the exact size; a read may ask for more or less.
static bool fits(const Setup& s, size_t size) { return s.type & 0x80 ? s.length > 0 : s.length == size; }
static std::vector<uint8_t> bytesOf(const uint8_t* p, size_t n) { return std::vector<uint8_t>(p, p + n); }
#define FT_BYTES(a) bytesOf(a, sizeof a)

const char* labelName(Label l) {
    static const char* n[] = {"verified", "decoded", "reported", "inferred", "assumed", "unknown"};
    return n[int(l)];
}

// The Ultra on a USB 1.1 port, built from the kext's table (F0111): interfaces 1 and 2, alternate settings 0 and 1, 2 channels, 48 kHz at most.
// No real unit's full-speed descriptors are known.
static std::vector<uint8_t> fullSpeedConfig(uint8_t channels) {
    std::vector<uint8_t> b = {9, 2, 0, 0, 3, 1, 0, 0xc0, 0,  9, 4, 0, 0, 0, 1, 1, 0, 0,  10, 0x24, 1, 0, 1, 10, 0, 2, 1, 2};
    const uint8_t frame = uint8_t(channels * 3); const uint16_t packet = uint16_t(49 * frame);
    for (uint8_t i : {uint8_t(1), uint8_t(2)}) {
        const uint8_t ep = i == 1 ? 0x01 : 0x81;
        for (uint8_t v : {9, 4, int(i), 0, 0, 1, 2, 0, 0,  9, 4, int(i), 1, 1, 1, 2, 0, 0,  7, 0x24, 1, 1, 1, 1, 0,  14, 0x24, 2, 1, int(channels), 3, 24, 2, 0x44, 0xac, 0, 0x80, 0xbb, 0,
                          9, 5, int(ep), 5, packet & 255, packet >> 8, 1, 0, 0,  7, 0x25, 1, 1, 0, 0, 0}) b.push_back(v);
    }
    b[2] = uint8_t(b.size()); b[3] = uint8_t(b.size() >> 8); return b;
}

DeviceModel::DeviceModel(const Model& m, PowerOn state, uint32_t seed, bool fullSpeed) : model_(m), fullSpeed_(fullSpeed && m.fullSpeed.channels) {
    switch (m.productId) {
        case 0x2081: device_ = FT_BYTES(kFtu8rDevice);   rawConfigs_ = {FT_BYTES(kFtu8rConfig1)}; break;
        case 0x2080: device_ = FT_BYTES(kFtUltraDevice); rawConfigs_ = {FT_BYTES(kFtUltraConfig1)}; break;
        case 0x2030: device_ = FT_BYTES(kFtC400Device);  rawConfigs_ = {FT_BYTES(kFtC400Config1)}; break;
        case 0x2031: device_ = FT_BYTES(kFtC600Device);  rawConfigs_ = {FT_BYTES(kFtC600Config1)}; break;
        case 0x2012: device_ = FT_BYTES(kFtProDevice);   rawConfigs_ = {FT_BYTES(kFtProConfig1), FT_BYTES(kFtProConfig2)}; break;
    }
    if (fullSpeed_) rawConfigs_ = {fullSpeedConfig(m.fullSpeed.channels)};
    for (auto& raw : rawConfigs_) { configs_.emplace_back(); configs_.back().parse(raw.data(), raw.size()); }
    frames_ = seed;                                  // only shifts the test tones
    resetControls(state);
}

void DeviceModel::resetControls(PowerOn state) {
    std::mt19937 rng{uint32_t(frames_ + 1)};
    auto any = [&](bool pass) -> int16_t {
        switch (state) {
            case PowerOn::Silent: return kSilence;
            case PowerOn::PassThrough: return pass ? int16_t(0) : kSilence;
            case PowerOn::AllOpen: return 0;
            case PowerOn::Random: return rng() % 4 == 0 ? kSilence : int16_t(-int(rng() % 20480));
        }
        return kSilence;
    };
    for (int i = 0; i < kMax; i++) {
        for (int o = 0; o < kMax; o++) mixer_[i][o] = any(i >= model_.sourceOfDaw(0) && i == model_.sourceOfDaw(o) && o < model_.dawChannels);
        send_[i] = any(false);
    }
    for (auto& r : returns_) r = any(false);
    for (auto& unit : trims_) for (auto& t : unit) t = any(true);
    gainsDirty_ = true;
}

void DeviceModel::unplug() {
    plugged_ = false; streams_.clear(); reports_.clear();
    std::fill(std::begin(alt_), std::end(alt_), uint8_t(0));
}

void DeviceModel::replug(PowerOn state) {
    streams_.clear(); std::fill(std::begin(alt_), std::end(alt_), uint8_t(0)); std::fill(std::begin(used_), std::end(used_), false);
    plugged_ = true; startedOnBus_ = !adapter_; configIndex_ = 0; external_ = false; setRate_ = 44100; hostControl_ = 0; masterKnob_ = 3;
    program_ = effectVolume_ = effectFeedback_ = 0; effectDuration_ = 0;
    resetControls(state);
}

uint32_t DeviceModel::actualRate() const {
    if (!external_) return setRate_;
    return spdifRate_ ? spdifRate_ : model_.isPlain() ? setRate_ : model_.noLockRate;     // the Pro runs on at the last rate (F0173)
}

// ---------------------------------------------------------------- control

Reply DeviceModel::unknown(const Setup& s, const char* why) {
    char b[120];
    std::snprintf(b, sizeof b, "%02x %02x %04x %04x %04x: %s", s.type, s.request, s.value, s.index, s.length, why);
    counters_.unknownRequests++; lastUnknown_ = b;
    Reply r; r.status = UsbStatus::Stall; return r;
}

Reply DeviceModel::control(const Setup& s, const std::vector<uint8_t>& out) {
    Reply r = answer(s, out);
    if (r.data.size() > s.length) r.data.resize(s.length);                // a read returns min(wLength, size): seen on a real C400
    return r;
}

Reply DeviceModel::answer(const Setup& s, const std::vector<uint8_t>& out) {
    Reply r;
    if (!plugged_) { r.status = UsbStatus::NoDevice; return r; }
    if (timeout_ > 0) { timeout_--; r.status = UsbStatus::Timeout; return r; }
    if (stall_ > 0) { stall_--; r.status = UsbStatus::Stall; return r; }
    if (!(s.type & 0x80) && out.size() != s.length) return unknown(s, "data length differs from wLength");
    if ((s.type & 0x60) == 0) return standard(s);
    if ((s.type & 0x1f) == 1) {
        uint8_t iface = uint8_t(s.index);
        const AltSetting* a = configuration().find(iface, 0);
        if (a && a->cls == 0xfe && (s.index >> 8) == 0) {          // DFU. The project never writes firmware.
            if (!(s.type & 0x80)) counters_.firmwareAttempts++;
            r.status = UsbStatus::Stall; return r;
        }
        if (a && a->cls == 3 && (s.index >> 8) == 0 && s.type == 0x21 && (s.request == 0x0a || s.request == 0x09)) return r;   // HID SET_IDLE, SET_REPORT
    }
    if ((s.type & 0x7f) == 0x22) return endpointRate(s, out);
    if ((s.type & 0x7f) != 0x21) return unknown(s, "request type");
    switch (model_.control) {
        case ControlStyle::Audio1Units: return audio1(s, out);
        case ControlStyle::Audio2Units: return audio2(s, out);
        case ControlStyle::None: break;
    }
    return unknown(s, "no units in this model");
}

Reply DeviceModel::standard(const Setup& s) {
    Reply r;
    auto give = [&](const std::vector<uint8_t>& d) { r.data.assign(d.begin(), d.begin() + long(std::min<size_t>(d.size(), s.length))); return r; };
    if (s.type == 0x80 && s.request == 6) {
        uint8_t kind = uint8_t(s.value >> 8), index = uint8_t(s.value);
        if (kind == 1) return give(device_);
        if (kind == 2 && index < rawConfigs_.size()) return give(rawConfigs_[index]);
        if (kind == 3) {
            if (index == 0) return give({4, 3, 9, 4});
            std::string t = index == 1 ? "M-Audio" : index == 2 ? model_.name : "";
            if (model_.control == ControlStyle::Audio2Units) { if (index == 4) t = "Line"; if (index == 6) t = std::string(model_.name) + " DFU"; }
            if (!t.empty()) {
                std::vector<uint8_t> d{uint8_t(2 + 2 * t.size()), 3};
                for (char c : t) { d.push_back(uint8_t(c)); d.push_back(0); }
                return give(d);
            }
        }
        r.status = UsbStatus::Stall; return r;
    }
    if (s.type == 0x80 && s.request == 8) return give({configuration().value});
    if (s.type == 0x00 && s.request == 9) {
        for (size_t i = 0; i < configs_.size(); i++) if (configs_[i].value == s.value) {
            configIndex_ = i; streams_.clear(); std::fill(std::begin(alt_), std::end(alt_), uint8_t(0)); return r;
        }
        return unknown(s, "configuration");
    }
    if (s.type == 0x01 && s.request == 0x0b) return setInterface(uint8_t(s.index), uint8_t(s.value));
    if (s.type == 0x81 && s.request == 0x0a) return give({altSetting(uint8_t(s.index))});
    if ((s.type & 0x80) && s.request == 0) return give({1, 0});
    if (s.type == 0x02 && s.request == 1) return r;                       // CLEAR_FEATURE(ENDPOINT_HALT)
    return unknown(s, "standard request");
}

Reply DeviceModel::setInterface(uint8_t iface, uint8_t alt) {
    Reply r;
    const AltSetting* a = configuration().find(iface, alt);
    if (!a || iface >= 8) return unknown({1, 0x0b, alt, iface, 0}, "no such alternate setting");
    if (!highSpeed() && a->data.address) {                                // isochronous budget of a full-speed frame
        size_t sum = a->data.maxPacket + a->feedback.maxPacket;
        for (auto& st : streams_) if (st.alt->interface != iface) sum += st.alt->data.maxPacket + st.alt->feedback.maxPacket;
        if (sum > 1023) { r.status = UsbStatus::NoBandwidth; return r; }
    }
    streams_.erase(std::remove_if(streams_.begin(), streams_.end(), [&](const Stream& st) { return st.alt->interface == iface; }), streams_.end());
    alt_[iface] = alt;
    if (a->data.address) {
        Stream st; st.alt = a; st.out = !(a->data.address & 0x80);
        if (model_.isPlain()) {
            for (int k : {0, 1}) if ((st.out ? model_.plain.out : model_.plain.in)[k] == iface) st.firstChannel = size_t(2 * k);
            st.slipped = !st.out && used_[iface]; used_[iface] = true;    // chosen again without starting the unit afresh: it slips (F0165)
        }
        if (st.out) st.ring.assign(size_t(a->channels) * 1024, 0);
        streams_.push_back(st);
    }
    if (model_.isPlain() && iface == model_.plain.in[1]) external_ = alt != 0;                                 // F0136
    if (model_.clockSelect == ClockSelect::CaptureAlt2 && (a->data.address & 0x80)) external_ = alt == 2;     // F0044
    return r;
}

Reply DeviceModel::level(bool set, int16_t& slot, const std::vector<uint8_t>& out) {
    Reply r;
    if (set) { slot = int16_t(le16(out.data())); gainsDirty_ = true; }
    else r.data = {uint8_t(slot), uint8_t(uint16_t(slot) >> 8)};
    return r;
}

Reply DeviceModel::bytes(bool set, uint8_t* slot, size_t n, const std::vector<uint8_t>& out) {
    Reply r;
    if (set) std::copy(out.begin(), out.begin() + long(n), slot); else r.data.assign(slot, slot + n);
    return r;
}

Reply DeviceModel::endpointRate(const Setup& s, const std::vector<uint8_t>& out) {
    bool set = s.type == 0x22;
    if (s.request != (set ? 0x01 : 0x81) || s.value != 0x0100 || s.length != 3 || model_.control == ControlStyle::Audio2Units) return unknown(s, "endpoint request");
    const Stream* target = nullptr;
    for (auto& st : streams_) if (st.alt->data.address == uint8_t(s.index)) target = &st;
    if (!target) return unknown(s, "rate for an endpoint that is not active");
    Reply r;
    if (!set) { uint32_t v = actualRate(); r.data = {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16)}; return r; }
    uint32_t v = le24(out.data());
    if (!target->alt->supports(v)) return unknown(s, "rate not in the descriptors");
    setRate_ = v;
    return r;
}

Reply DeviceModel::audio1(const Setup& s, const std::vector<uint8_t>& out) {
    bool set = s.type == 0x21;
    uint8_t unit = uint8_t(s.index >> 8);
    if (!set && s.request == 0x85 && s.value == 0x0100 && s.index == 0x0504 && fits(s, model_.statusBytes)) { Reply r; r.data = status(); return r; }
    if (s.request != (set ? 0x01 : 0x81) || uint8_t(s.index) != 0) return unknown(s, "unit request");
    int lo = s.value & 0xff, hi = s.value >> 8;
    if (unit == model_.mixerUnit && fits(s, 2)) {
        if (s.value == 0xffff && set) {
            int16_t v = int16_t(le16(out.data()));
            for (auto& row : mixer_) for (auto& n : row) n = v;
            for (auto& n : send_) n = v;
            gainsDirty_ = true; return Reply();
        }
        if (lo >= 1 && lo <= model_.mixerInputs && hi >= 1 && hi <= model_.mixerOutputs) return level(set, mixer_[lo - 1][hi - 1], out);
        if (lo >= 1 && lo <= model_.mixerInputs && hi == model_.mixerOutputs + 1) return level(set, send_[lo - 1], out);
    }
    if (hi == 2 && fits(s, 2) && unit == model_.returnsUnit && lo >= 1 && lo <= 4) return level(set, returns_[lo - 1], out);
    if (hi == 2 && fits(s, 2) && (unit == 8 || unit == 9) && lo >= 1 && lo <= 6) return level(set, trims_[unit - 8][lo - 1], out);
    if (unit == model_.effectsUnit && lo == 0) {
        if (hi == 1 && set && (s.length == 1 || s.length == 2)) { program_ = out[0]; return Reply(); }
        if (hi == 1 && !set) { Reply r; r.data = {program_, 0}; return r; }
        if (hi == 2 && fits(s, 1)) return bytes(set, &effectVolume_, 1, out);
        if (hi == 3 && fits(s, 2)) return bytes(set, reinterpret_cast<uint8_t*>(&effectDuration_), 2, out);
        if (hi == 4 && fits(s, 1)) return bytes(set, &effectFeedback_, 1, out);
    }
    return unknown(s, "unit, channel or length");
}

Reply DeviceModel::audio2(const Setup& s, const std::vector<uint8_t>& out) {
    bool set = s.type == 0x21;
    uint8_t unit = uint8_t(s.index >> 8);
    if (uint8_t(s.index) != 1) return unknown(s, "interface");
    if (s.request == 3 && unit == 0x20) {
        int reg = s.value;
        if (reg == model_.regHostControl && fits(s, 1)) return bytes(set, &hostControl_, 1, out);
        if (reg == model_.regButtonTable && fits(s, 16)) return bytes(set, buttonTable_, 16, out);
        if (reg == model_.regButtonPosition && fits(s, 1)) {
            if (set) { buttonPosition_ = out[0] & 7; buttonPressed_ = false; return Reply(); }
            Reply r; r.data = {uint8_t(buttonPosition_ | (buttonPressed_ ? 0x80 : 0))}; buttonPressed_ = false; return r;
        }
        if (reg == model_.regTransportTable && fits(s, 10)) return bytes(set, transportTable_, 10, out);
        if (reg == model_.regMasterKnob && fits(s, 1)) return bytes(set, &masterKnob_, 1, out);
        if (reg == model_.regPowerMode && fits(s, 1) && !set) { Reply r; r.data = {uint8_t(adapter_ ? 0 : 1)}; return r; }
        if (reg == 0x0f && fits(s, 4)) return bytes(set, diagnostics_, 4, out);
        if (reg == model_.regMeters && !set && fits(s, model_.statusBytes)) { Reply r; r.data = status(); return r; }
        return unknown(s, "register or length");
    }
    if (s.request != 1) return unknown(s, "unit request");
    if (unit == 0x80 && s.value == 0x0100 && fits(s, 1)) {
        uint8_t v = external_ ? 2 : 1;
        if (set && (out[0] < 1 || out[0] > 2)) return unknown(s, "clock source");
        Reply r = bytes(set, &v, 1, out); external_ = v == 2; return r;
    }
    if ((unit == 0x81 || unit == 0x82) && s.value == 0x0100 && fits(s, 4)) {
        if (set && unit == 0x82) return unknown(s, "the S/PDIF rate is read-only");
        if (set) {
            uint32_t v = le24(out.data()) | uint32_t(out[3]) << 24;
            if (v != 44100 && v != 48000 && v != 88200 && v != 96000) return unknown(s, "rate");
            setRate_ = v; return Reply();
        }
        uint32_t v = unit == 0x81 ? setRate_ : spdifRate_;
        Reply r; r.data = {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)}; return r;
    }
    if (unit == 0x82 && s.value == 0x0200 && fits(s, 1) && !set) { Reply r; r.data = {uint8_t(spdifRate_ ? 1 : 0)}; return r; }
    int node = s.value - 0x0100;
    if (unit == model_.mixerUnit && fits(s, 2) && node >= 0 && node < model_.mixerInputs * model_.mixerOutputs)
        return level(set, mixer_[node / model_.mixerOutputs][node % model_.mixerOutputs], out);
    if (unit == model_.sendUnit && fits(s, 2) && node >= 0 && node < model_.sendInputs) return level(set, send_[node], out);
    if (unit == model_.effectsUnit) {
        if (s.value == 0x0200 && fits(s, 1)) return bytes(set, &program_, 1, out);
        if (s.value == 0x0300 && fits(s, 1)) return bytes(set, &effectVolume_, 1, out);
        if (s.value == 0x0400 && fits(s, 2)) return bytes(set, reinterpret_cast<uint8_t*>(&effectDuration_), 2, out);
        if (s.value == 0x0500 && fits(s, 1)) return bytes(set, &effectFeedback_, 1, out);
    }
    return unknown(s, "entity, control or length");
}

// Meter block: 8R/Ultra F0071; C400 F0091; C600 F0093. Peak since the previous read (assumed).
std::vector<uint8_t> DeviceModel::status() {
    std::vector<uint8_t> b;
    auto put = [&](uint16_t v) { b.push_back(uint8_t(v)); b.push_back(uint8_t(v >> 8)); };
    auto meter = [&](double& v) { put(uint16_t(std::min(32767.0, v * 32768.0))); v = 0; };
    for (int i = 0; i < model_.hardwareInputs; i++) meter(meterIn_[i]);
    for (int i = 0; i < model_.dawChannels; i++) meter(meterDaw_[i]);
    for (int i = 0; i < model_.hardwareOutputs; i++) meter(meterOut_[i]);
    if (model_.control == ControlStyle::Audio2Units) meter(meterSend_);
    meter(meterReturn_[0]); meter(meterReturn_[1]);
    if (model_.control == ControlStyle::Audio1Units) {
        uint32_t r = actualRate();
        uint16_t w = uint16_t((r == 48000 ? 1 : r == 88200 ? 2 : r == 96000 ? 3 : 0) << 8);
        if (!spdifRate_) w |= 0x3000;                                     // bits 12 and 13
        if (model_.busInputsOff) w |= uint16_t(!adapter_ | startedOnBus_ << 1);      // F0112
        put(w);
    }
    return b;
}

// ---------------------------------------------------------------- streaming

void DeviceModel::isoOut(uint8_t ep, const uint8_t* data, size_t length) {
    for (auto& st : streams_) if (st.out && st.alt->data.address == ep) {
        size_t ch = st.alt->channels, width = st.alt->bytesPerSample, frame = ch * width, cap = st.ring.size() / ch;
        if (length > st.alt->data.maxPacket || length % frame) { counters_.badPackets++; return; }
        outSizes.insert(length / frame);
        size_t n = length / frame, limit = size_t(actualRate() / 250);    // 4 ms of buffer (assumed)
        if (st.fill + n > std::min(cap, limit)) { counters_.overruns++; return; }
        for (size_t f = 0; f < n; f++) for (size_t c = 0; c < ch; c++) {
            const uint8_t* p = data + (f * ch + c) * width; uint32_t v = 0;
            const bool big = model_.plain.bigEndian24 && width == 3;
            for (size_t k = 0; k < width; k++) v |= uint32_t(p[big ? width - 1 - k : k]) << (8 * (k + 4 - width));
            st.ring[((st.read + st.fill + f) % cap) * ch + c] = int32_t(v);
        }
        st.fill += n;
        return;
    }
    counters_.badPackets++;
}

const std::vector<uint8_t>& DeviceModel::isoIn(uint8_t ep) const {
    for (auto& st : streams_) {
        if (!st.out && st.alt->data.address == ep) return st.packet;
        if (st.alt->feedback.address && st.alt->feedback.address == ep) return st.feedbackPacket;
    }
    return empty_;
}

bool DeviceModel::popFrame(Stream& st, double* daw) {
    size_t ch = st.alt->channels, cap = st.ring.size() / ch;
    if (!st.primed) { if (st.fill >= actualRate() / 1000 * (highSpeed() ? 1 : 2)) st.primed = true; else return false; }   // starts at 1 ms, or two packets at full speed (assumed)
    if (!st.fill) { counters_.underruns++; st.primed = false; return false; }
    if (st.alt->pcm()) for (size_t c = 0; c < ch; c++) daw[st.firstChannel + c] = st.ring[st.read * ch + c] / 2147483648.0;
    else if (encoded) encoded(int16_t(st.ring[st.read * ch] >> 16), int16_t(st.ring[st.read * ch + 1] >> 16));
    st.read = (st.read + 1) % cap; st.fill--;
    return true;
}

void DeviceModel::refreshGains() {
    for (int i = 0; i < kMax; i++) { for (int o = 0; o < kMax; o++) mixGain_[i][o] = gainFromLevel(mixer_[i][o]); sendGain_[i] = gainFromLevel(send_[i]); }
    for (int i = 0; i < 4; i++) returnGain_[i] = gainFromLevel(returns_[i]);
    gainsDirty_ = false;
}

void DeviceModel::mixFrame(const double* hw, const double* daw, double* out) {
    if (!model_.hasMixer()) { std::copy(daw, daw + model_.hardwareOutputs, out); return; }
    double src[kMax] = {};
    for (int i = 0; i < model_.hardwareInputs; i++) src[model_.sourceOfHardware(i)] = hw[i];
    for (int i = 0; i < model_.dawChannels; i++) src[model_.sourceOfDaw(i)] = daw[i];
    double bus = 0;
    for (int i = 0; i < model_.sendInputs; i++) bus += src[i] * sendGain_[i];
    double wet = bus * effectVolume_ / (model_.control == ControlStyle::Audio2Units ? 255.0 : 127.0);                             // level-correct placeholder: the effect itself is not modelled
    if (!model_.returnsUnit) src[model_.sourceOfReturn(0)] = src[model_.sourceOfReturn(1)] = wet;
    for (int o = 0; o < model_.mixerOutputs; o++) {
        double v = 0;
        for (int i = 0; i < model_.mixerInputs; i++) v += src[i] * mixGain_[i][o];
        if (model_.returnsUnit && o < 4) v += wet * returnGain_[o];
        out[o] = std::max(-1.0, std::min(1.0, v));
    }
    meterSend_ = std::max(meterSend_, std::fabs(bus));
    for (auto& m : meterReturn_) m = std::max(m, std::fabs(wet));
}

void DeviceModel::tick() {
    if (!plugged_) return;
    ticks_++;
    if (gainsDirty_) refreshGains();
    uint32_t rate = actualRate();
    // A plain unit on its own clock follows the Mac's USB clock, and so sends a packet one frame short now and then and one long to make up (the real Pro, with
    // and without outputs: docs/feasibility/pro-stream-14.8.9.log). On S/PDIF it follows the source, which drifts. The mixer units have a crystal.
    const bool plain = model_.isPlain(), steady = plain ? !external_ : external_ && spdifRate_;
    double perTick = rate * (1.0 + (steady ? 0.0 : drift_) * 1e-6) / ticksPerSecond();
    const double before = phase_; phase_ += perTick;
    int n = int(phase_); phase_ -= n;
    if (plain && steady && ticks_ % 200 == 60 && n > int(rate / 1000) - !(rate % 1000)) { n--; phase_ += 1; }      // never below 44 or 88 at the fractional rates
    bool gap = zeroLength_ > 0; if (gap) zeroLength_--;
    for (auto& st : streams_) if (!st.out) st.packet.clear();
    bool bus = !adapter_ || (startedOnBus_ && model_.control == ControlStyle::Audio1Units), muted = false;
    for (auto& st : streams_) if (st.out && !st.alt->pcm() && st.primed) muted = true;      // AC-3 pass-through mutes analog
    for (int f = 0; f < n; f++, frames_++) {
        double hw[kMax] = {}, daw[kMax] = {}, out[kMax] = {};
        for (int i = 0; i < model_.hardwareInputs; i++) if (tones_[i].amplitude != 0 && !muted)
            hw[i] = tones_[i].amplitude * std::sin(2 * M_PI * std::fmod(tones_[i].hz * double(frames_) / rate, 1.0));
        if (loopback_) for (int i = 0; i < model_.hardwareInputs; i++) hw[i] = cable_[i];
        if (source) { soundTime_ = (double(ticks_ - 1) + (f + 1 - before) / perTick) / ticksPerSecond(); source(frames_, hw); }
        if (bus) for (int i = 0; i < model_.hardwareInputs; i++) if (model_.busInputsOff >> i & 1) hw[i] = 0;
        for (auto& st : streams_) if (st.out) popFrame(st, daw);
        mixFrame(hw, daw, out);
        if (bus) for (int o = 0; o < model_.hardwareOutputs; o++) if (model_.busOutputsOff >> o & 1) out[o] = 0;
        if (tap) tap(out);
        std::copy(out, out + kMax, cable_);
        for (int i = 0; i < model_.hardwareInputs; i++) meterIn_[i] = std::max(meterIn_[i], std::fabs(hw[i]));
        for (int i = 0; i < model_.dawChannels; i++) meterDaw_[i] = std::max(meterDaw_[i], std::fabs(daw[i]));
        for (int o = 0; o < model_.hardwareOutputs; o++) {
            double v = muted ? 0 : std::fabs(out[o]);
            outPeak_[o] = std::max(outPeak_[o], v); meterOut_[o] = std::max(meterOut_[o], v);
        }
        if (!gap) for (auto& st : streams_) if (!st.out) for (int c = 0; c < st.alt->channels; c++) {
            double v = hw[st.firstChannel + size_t(c)]; int32_t q = int32_t(std::min(2147483647.0, std::max(-1.0, v) * 2147483648.0));
            const int width = st.alt->bytesPerSample; const bool big = model_.plain.bigEndian24 && width == 3;
            for (int k = 4 - width; k < 4; k++) st.packet.push_back(uint8_t(uint32_t(q) >> (8 * (big ? 7 - width - k : k))));
        }
    }
    for (auto& st : streams_) if (st.slipped && !st.packet.empty()) { st.packet.insert(st.packet.begin(), st.carry); st.carry = st.packet.back(); st.packet.pop_back(); }
    uint32_t fb = uint32_t(perTick * 16384.0 + 0.5);                      // 10.14 fixed point
    for (auto& st : streams_) if (st.alt->feedback.address) st.feedbackPacket = {uint8_t(fb), uint8_t(fb >> 8), uint8_t(fb >> 16)};
}

void DeviceModel::resetPeaks() { std::fill(std::begin(outPeak_), std::end(outPeak_), 0.0); }

// ---------------------------------------------------------------- C-series buttons

void DeviceModel::keyReport(uint8_t modifier, uint8_t key) {
    reports_.push_back({modifier, 0, key, 0, 0, 0, 0, 0}); reports_.push_back(std::vector<uint8_t>(8, 0));
}

void DeviceModel::pressMulti() {
    if (model_.regButtonTable == kNone) return;
    for (int k = 0; k < 8; k++) {                                         // empty steps are skipped
        int i = (buttonPosition_ + k) & 7;
        if (!buttonTable_[2 * i] && !buttonTable_[2 * i + 1]) continue;
        keyReport(buttonTable_[2 * i], buttonTable_[2 * i + 1]);
        buttonPosition_ = uint8_t((i + 1) & 7); buttonPressed_ = true; return;
    }
}

void DeviceModel::pressTransport(int b) {
    if (model_.regTransportTable != kNone && b >= 0 && b < 5) keyReport(transportTable_[2 * b], transportTable_[2 * b + 1]);
}

bool DeviceModel::interruptIn(std::vector<uint8_t>& report) {
    if (reports_.empty()) return false;
    report = reports_.front(); reports_.pop_front(); return true;
}

// ---------------------------------------------------------------- provenance

std::vector<Behaviour> DeviceModel::provenance() const {
    using L = Label; std::vector<Behaviour> p;
    auto add = [&](const char* w, L l, const char* e) { p.push_back({w, l, e}); };
    bool a1 = model_.control == ControlStyle::Audio1Units, a2 = model_.control == ControlStyle::Audio2Units;
    if (model_.productId == 0x2081) {
        add("device descriptor, first 32 configuration bytes, total length, strings 1-2", L::Verified, "8R capture (HW01)");
        add("the rest of the configuration descriptor", L::Inferred, "copied from the Ultra's dump (HW01)");
        add("mixer, sends, returns, unit 9, effects, rate requests", L::Verified, "8R capture, F0084");
    } else if (a1) {
        add("descriptors", L::Verified, "Ultra dump, F0082");
        add("mixer, sends, returns, effects, rate requests", L::Decoded, "same helper code as the 8R, F0031");
    }
    if (a2) {
        add("descriptors", L::Verified, "C400 and C600 dumps, F0081");
        add("mixer, sends, effects, clock, host control, Multi table, master knob", model_.productId == 0x2030 ? L::Verified : L::Decoded, "C400 capture F0087 F0088; C600 helper F0092");
        add("S/PDIF lock and rate on clock 0x82", L::Decoded, "F0089");
        add("meter block layout", model_.productId == 0x2030 ? L::Decoded : L::Inferred, "F0091, F0093");
        add("Multi position: bit 7 = pressed, cleared by reading", L::Assumed, "the helper tests bit 7 (R14)");
        add("button tables: modifier then key, transport order", L::Verified, "M-Audio's panel, F0103");
        add("button reports in HID boot-keyboard form", L::Assumed, "the report descriptor was not dumped");
        add("effect volume scale 0 to 255", L::Decoded, "F0101");
        if (model_.regPowerMode != kNone) add("power mode register 0x0A: 1 = bus power, 0 = adapter", L::Decoded, "M-Audio's panel shows it so, F0100");
    }
    if (a1 || a2) add("class-specific audio endpoint descriptors: content", L::Inferred, "size and count from wTotalLength");
    if (a1) {
        add("capture alternate setting 2 = clock from S/PDIF", L::Inferred, "F0044");
        add("meter words and rate code in the 54-byte block", L::Decoded, "F0008 F0009 F0071");
        add("status bits 12 and 13 both mean no S/PDIF lock", L::Inferred, "F0010 F0074");
        add("mixer value 0xFFFF writes every cross-point", L::Inferred, "F0085");
        add("units 8 and 9 are stored and have no effect on sound", L::Unknown, "F0069");
    }
    if (model_.isPlain()) {
        add("descriptors, both configurations", L::Verified, "read from the real unit, F0157");
        add("1023 isochronous bytes per frame in total", L::Verified, "the manual's bandwidth table F0079, refused by the real bus F0158");
        add("24-bit samples big-endian, 16-bit little-endian", L::Verified, "F0159");
        add("an input interface chosen again without starting the unit afresh slips by one byte, every time", L::Inferred, "the real unit does it some of the time, F0165");
        add("every audio endpoint takes the rate, inputs too, whatever its descriptor says", L::Verified, "F0174");
        add("S/PDIF in on: the unit follows it; without a signal it runs on at the last rate", L::Verified, "F0171, F0173");
    } else {
        add("rate without S/PDIF lock", L::Reported, "manuals");
        add("effect sound: not modelled, only its level", L::Assumed, "by design");
        add("power-on mixer state: chosen by the caller", L::Unknown, "EMULATOR_PLAN_v1 §5");
    }
    if (model_.busInputsOff) add("channels lost on bus power", L::Reported, "F0075, F0076, F0117");
    if (a1 && model_.busInputsOff) add("status bits 0 and 1: on bus power now, started on bus power; both must be clear for the full unit", L::Decoded, "F0112, F0113");
    if (fullSpeed_) add("USB 1.1: descriptors built from the kext's table; that the mixer answers there", L::Inferred, "F0111");
    add("AC-3 output mutes the analog side", L::Reported, "manuals");
    add("output buffer: starts at 1 ms (2 ms at full speed, where a packet is 1 ms), overflows at 4 ms", L::Assumed, "no evidence; with one packet M-Audio's own pacing would underrun (R24)");
    add("one clock for all endpoints; crystal drift set by the caller", L::Assumed, "by design");
    add("unknown requests stall", L::Assumed, "standard USB behaviour");
    add("firmware (DFU) requests are refused and counted", L::Assumed, "project rule: never write firmware");
    return p;
}

}} // namespace ft::emu
