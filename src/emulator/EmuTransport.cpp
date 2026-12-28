#include "EmuTransport.h"
#include <algorithm>
#include <cstring>

namespace ft { namespace emu {

Reply EmuTransport::control(const Setup& s, const std::vector<uint8_t>& out) {
    if (logging) log.push_back(s);
    if (s.type == 1 && s.request == 0x0b)                                    // a new alternate setting ends the streams of that interface
        for (auto& a : unit_.configuration().alts) if (a.interface == uint8_t(s.index) && a.data.address) abort(a.data.address);
    Reply r = unit_.control(s, out);
    if (r.status != UsbStatus::NoDevice) advance(uint64_t(controlPackets));
    return r;
}

UsbStatus EmuTransport::reset(uint8_t configuration) {
    if (!unit_.plugged()) return UsbStatus::NoDevice;
    resets++; for (auto& p : pipes_) abort(p.first);
    unit_.replug(); advanceMs(resetMs);
    return unit_.control({0, 9, configuration, 0, 0}).status;
}

UsbStatus EmuTransport::submit(IsoTransfer& t) {
    if (gone_) return UsbStatus::NoDevice;
    auto& q = pipes_[t.endpoint];
    if (t.firstPacket <= now_ || (q.empty() && double(t.firstPacket - now_) < startLeadMs * packetsPerSecond() / 1000)) { refused++; return UsbStatus::TooLate; }
    if (!q.empty() && t.firstPacket < q.back().t->firstPacket + q.back().t->packets.size()) return UsbStatus::TooLate;
    q.push_back({&t, 0}); return UsbStatus::Ok;
}

void EmuTransport::abort(uint8_t ep) {
    std::vector<IsoTransfer*> all; for (auto& q : pipes_[ep]) all.push_back(q.t);
    pipes_[ep].clear();
    unseen_.erase(std::remove_if(unseen_.begin(), unseen_.end(), [&](const Unseen& u) { return u.t->endpoint == ep; }), unseen_.end());
    for (size_t i = 0; i < finished_.size();) if (finished_[i].t->endpoint == ep) { all.push_back(finished_[i].t); finished_.erase(finished_.begin() + long(i)); } else i++;
    for (auto* t : all) { auto f = t->completed; if (f) f(*t, UsbStatus::Aborted); }
}

void EmuTransport::deliver() {
    unseen_.erase(std::remove_if(unseen_.begin(), unseen_.end(), [&](const Unseen& u) { if (u.due > now_) return false; u.packet->done = true; return true; }), unseen_.end());     // by the hardware, held up or not
    if (now_ < heldUntil_) return;
    while (!finished_.empty() && finished_.front().due <= now_) {
        Finished f = finished_.front(); finished_.pop_front(); auto call = f.t->completed; if (call) call(*f.t, f.status);
    }
}

void EmuTransport::advance(uint64_t packets) {
    for (uint64_t k = 0; k < packets; k++) {
        bool gone = !unit_.plugged();
        if (gone && !gone_) unseen_.clear();
        if (gone && !gone_) for (auto& p : pipes_) { for (auto& q : p.second) finished_.push_back({q.t, UsbStatus::NoDevice, now_}); p.second.clear(); }
        gone_ = gone;
        auto current = [&](Queued& q, size_t& i) { if (now_ < q.t->firstPacket) return false; i = size_t(now_ - q.t->firstPacket); return i < q.t->packets.size(); };
        auto finish = [&](std::deque<Queued>& q, size_t i, int delay) { if (i + 1 == q.front().t->packets.size()) { finished_.push_back({q.front().t, UsbStatus::Ok, now_ + uint64_t(delay)}); q.pop_front(); } };
        auto show = [&](Queued& q, size_t i, int delay) { unseen_.push_back({q.t, &q.t->packets[i], now_ + 1 + uint64_t(q.t->packets.size() - 1 - i) + uint64_t(delay)}); };      // when the whole transfer is done, as macOS does (F0182)
        double time = hostNanos() + (jitterNanos > 0 ? jitterNanos * (double(rng_() % 2001) / 1000 - 1) : 0); size_t i = 0;
        for (auto& p : pipes_) if (!(p.first & 0x80) && !p.second.empty() && current(p.second.front(), i)) {
            Queued& q = p.second.front(); IsoPacket& k2 = q.t->packets[i];
            unit_.isoOut(p.first, q.t->buffer + q.offset, k2.requested);
            q.offset += k2.requested; k2.actual = k2.requested; k2.hostTime = uint64_t(time); show(q, i, 0); finish(p.second, i, completionDelay);
        }
        unit_.tick();
        for (auto& p : pipes_) if ((p.first & 0x80) && !p.second.empty() && current(p.second.front(), i)) {
            Queued& q = p.second.front(); IsoPacket& k2 = q.t->packets[i]; const auto& d = unit_.isoIn(p.first);
            size_t n = std::min<size_t>(d.size(), k2.requested); std::memcpy(q.t->buffer + q.offset, d.data(), n);
            if (failInput_ > 0) { failInput_--; k2.status = UsbStatus::Stall; n = 0; }
            if (cutInput_ > 0 && n) { cutInput_--; n /= 2; }
            q.offset += k2.requested; k2.actual = uint16_t(n); k2.hostTime = uint64_t(time);
            show(q, i, inputDelay);
            finish(p.second, i, std::max(completionDelay, inputDelay + 1));
        }
        now_++; deliver();
    }
}

}} // namespace ft::emu
