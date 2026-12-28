#include "Port.h"
#include <algorithm>

namespace ft { namespace midi {

void Link::send(const uint8_t* bytes, size_t n) {
    std::unique_lock<std::mutex> g(lock_);
    encoder_.feed(bytes, n, [&](const Event& e) { if (queue_.size() < kMostWaiting) queue_.push_back(e); });
    pump(g);
}

void Link::pump(std::unique_lock<std::mutex>& g) {
    if (writing_ || queue_.empty()) return;
    std::vector<uint8_t> out; const size_t n = std::min(queue_.size(), std::max<size_t>(1, limit_ / 4));
    for (size_t i = 0; i < n; i++) { out.insert(out.end(), queue_.front().begin(), queue_.front().end()); queue_.pop_front(); }
    writing_ = true; g.unlock();                                                                // the port may answer from another thread at once
    const bool taken = port->write(out.data(), out.size());
    g.lock(); if (!taken) { writing_ = false; queue_.clear(); encoder_.reset(); }               // unplugged: late notes are worse than none
}

void Link::written(bool ok) {
    std::unique_lock<std::mutex> g(lock_); writing_ = false;
    if (!ok) { queue_.clear(); encoder_.reset(); return; }
    pump(g);
}

void Link::flush() { std::lock_guard<std::mutex> g(lock_); queue_.clear(); encoder_.reset(); }

void Link::received(const uint8_t* p, size_t n, uint64_t at) {
    std::vector<Event> in; for (; n >= 4; p += 4, n -= 4) { Event e = {{p[0], p[1], p[2], p[3]}}; if (decodedLength(e)) in.push_back(e); }
    if (!in.empty()) receive_(in, at);
}

}} // namespace ft::midi
