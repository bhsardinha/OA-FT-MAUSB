// MIDI bytes to USB-MIDI events (4 bytes each: USB MIDI 1.0, section 4) and back. One cable. No I/O here.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace ft { namespace midi {

using Event = std::array<uint8_t, 4>;

// A stream of MIDI bytes, cut anywhere; SysEx may be split over calls and real-time bytes may sit inside it.
class Encoder {
public:
    void feed(const uint8_t* bytes, size_t n, const std::function<void(const Event&)>& out);
    void reset() { status_ = 0; have_ = 0; sysex_ = false; }
private:
    uint8_t status_ = 0, held_[3] = {}; int have_ = 0; bool sysex_ = false;
};

// How many MIDI bytes an event carries; they are its bytes 1, 2, 3. 0: padding or reserved.
int decodedLength(const Event&);

}} // namespace ft::midi
