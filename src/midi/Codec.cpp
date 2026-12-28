#include "Codec.h"

namespace ft { namespace midi {

static int dataBytes(uint8_t status) {          // after the status byte; -1: undefined
    if (status < 0xf0) return (status & 0xe0) == 0xc0 ? 1 : 2;
    switch (status) { case 0xf1: case 0xf3: return 1; case 0xf2: return 2; case 0xf6: return 0; default: return -1; }
}

void Encoder::feed(const uint8_t* p, size_t n, const std::function<void(const Event&)>& out) {
    for (const uint8_t* end = p + n; p < end; p++) {
        const uint8_t b = *p;
        if (b >= 0xf8) { out({{0x0f, b, 0, 0}}); continue; }                                    // real time: never disturbs what is under way
        if (sysex_ && (b < 0x80 || b == 0xf7)) {
            held_[have_++] = b;
            if (b == 0xf7) { out({{uint8_t(0x04 + have_), held_[0], uint8_t(have_ > 1 ? held_[1] : 0), uint8_t(have_ > 2 ? held_[2] : 0)}}); sysex_ = false; have_ = 0; }
            else if (have_ == 3) { out({{0x04, held_[0], held_[1], held_[2]}}); have_ = 0; }
            continue;
        }
        if (b == 0xf0) { sysex_ = true; status_ = 0; held_[0] = b; have_ = 1; continue; }
        if (b == 0xf7) { out({{0x05, b, 0, 0}}); continue; }                                    // the end of a SysEx whose start we did not see
        if (b >= 0x80) {                                                                       // a new message; an unfinished one is dropped
            sysex_ = false; have_ = 0; status_ = dataBytes(b) < 0 ? 0 : b;
            if (b == 0xf6) { out({{0x05, b, 0, 0}}); status_ = 0; }
            continue;
        }
        if (!status_) continue;                                                                // data that belongs to nothing
        held_[have_++] = b; const int need = dataBytes(status_); if (have_ < need) continue;
        out({{uint8_t(status_ < 0xf0 ? status_ >> 4 : need + 1), status_, held_[0], uint8_t(need > 1 ? held_[1] : 0)}});
        have_ = 0; if (status_ >= 0xf0) status_ = 0;                                           // channel messages may go on under the same status
    }
}

int decodedLength(const Event& e) {
    static const uint8_t n[16] = {0, 0, 2, 3, 3, 1, 2, 3, 3, 3, 3, 3, 2, 2, 3, 1};
    return n[e[0] & 15];
}

}} // namespace ft::midi
