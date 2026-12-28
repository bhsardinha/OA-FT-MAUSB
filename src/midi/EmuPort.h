// An emulated MIDI port with the Ultra's endpoint: it takes 8 bytes per transfer and loses a longer one whole (assumed: no unit was seen, F0125).
// A cable joins its DIN output to its input, at DIN speed. For test builds only.
#pragma once
#include "Port.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mach/mach_time.h>
#include <thread>

namespace ft { namespace midi {

class EmuPort : public Port {
public:
    explicit EmuPort(size_t packet = 8, double bytesPerSecond = 3125) : packet_(packet), speed_(bytesPerSecond) {}
    ~EmuPort() override { stop(); }
    void start(std::weak_ptr<Listener> l) override { listener_ = std::move(l); quit_ = false; thread_ = std::thread([this] { run(); }); }
    bool write(const uint8_t* p, size_t n) override {
        std::lock_guard<std::mutex> g(lock_); if (quit_ || failing) return false;
        writes++; if (n > longest) longest = n; if (n > packet_) { lost++; n = 0; }
        pending_.assign(p, p + n); full_ = true; wake_.notify_all(); return true;
    }
    void stop() override {
        { std::lock_guard<std::mutex> g(lock_); quit_ = true; wake_.notify_all(); }
        if (thread_.joinable()) { if (thread_.get_id() == std::this_thread::get_id()) thread_.detach(); else thread_.join(); }
    }
    std::atomic<size_t> writes{0}, longest{0}, lost{0}; std::atomic<bool> failing{false};
private:
    void run() {
        auto next = std::chrono::steady_clock::now();
        for (;;) {
            std::vector<uint8_t> d;
            { std::unique_lock<std::mutex> g(lock_); wake_.wait(g, [&] { return quit_ || full_; }); if (quit_) return; d.swap(pending_); full_ = false; }
            int bytes = 0; for (size_t i = 0; i + 4 <= d.size(); i += 4) bytes += decodedLength({{d[i], d[i + 1], d[i + 2], d[i + 3]}});
            next = std::max(next, std::chrono::steady_clock::now()) + std::chrono::microseconds(int64_t(bytes * 1e6 / speed_));
            std::this_thread::sleep_until(next);
            auto l = listener_.lock(); if (!l) return;
            if (!d.empty()) l->received(d.data(), d.size(), mach_absolute_time());
            l->written(true);
        }
    }
    const size_t packet_; const double speed_; std::weak_ptr<Listener> listener_; std::mutex lock_; std::condition_variable wake_; std::vector<uint8_t> pending_;
    bool full_ = false, quit_ = true; std::thread thread_;
};

}} // namespace ft::midi
