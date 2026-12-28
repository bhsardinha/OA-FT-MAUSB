// One unit's MIDI port: the USB side (Port: IOUSBLib or emulated) and what we do with it (Link).
#pragma once
#include "Codec.h"
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace ft { namespace midi {

class Port {
public:
    struct Listener {
        virtual ~Listener() = default;
        virtual void received(const uint8_t* bytes, size_t n, uint64_t hostTime) = 0;           // one USB transfer, 4 bytes per event
        virtual void written(bool ok) = 0;
    };
    virtual ~Port() = default;
    virtual void start(std::weak_ptr<Listener>) = 0;                                            // begin to read
    virtual bool write(const uint8_t* bytes, size_t n) = 0;                                     // one at a time; written() follows unless false. The bytes are copied
    virtual void stop() = 0;                                                                    // no more traffic; safe to call twice
    uint16_t product = 0; uint32_t location = 0; std::string name;
};

class Link : public Port::Listener, public std::enable_shared_from_this<Link> {
public:
    using Receive = std::function<void(const std::vector<Event>&, uint64_t hostTime)>;
    // limit: the most bytes a transfer to the unit may hold (Model::midiPacket), whatever size macOS says the pipe has.
    Link(std::shared_ptr<Port> p, size_t limit, Receive r) : port(std::move(p)), limit_(limit), receive_(std::move(r)) {}
    void start() { port->start(shared_from_this()); }
    void send(const uint8_t* bytes, size_t n);                                                  // any thread
    void flush();                                                                               // forget what has not left yet
    size_t waiting() const { std::lock_guard<std::mutex> g(lock_); return queue_.size(); }
    void received(const uint8_t*, size_t, uint64_t) override;
    void written(bool ok) override;
    const std::shared_ptr<Port> port;
private:
    static constexpr size_t kMostWaiting = 1 << 20;                                             // events: a unit that takes nothing must not eat the memory
    void pump(std::unique_lock<std::mutex>&);
    mutable std::mutex lock_; std::deque<Event> queue_; Encoder encoder_; bool writing_ = false; const size_t limit_; const Receive receive_;
};

}} // namespace ft::midi
