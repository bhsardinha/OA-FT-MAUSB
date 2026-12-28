// The C-series' own controls: which output pairs the master knob moves, and the keys its buttons send. The unit is a USB keyboard and sends
// the keys itself; the driver only writes its tables (F0088, F0103, F0104). Models without these registers ignore it.
#pragma once
#include <cstdint>

namespace ft {

struct FrontPanel {
    static constexpr int kSteps = 8, kTransport = 5;                          // transport: Rewind, Fast Forward, Stop, Play, Record (C600)
    enum : uint8_t { kControl = 1, kShift = 2, kOption = 4, kCommand = 8 };
    struct Key { uint8_t modifiers, code; };                                 // code: USB keyboard usage; 0 = nothing, the Multi button skips it
    uint8_t knob = 0xff;                                                     // bit n: output pair n+1 follows the knob; off = full level
    Key multi[kSteps] = {{0, 0x5b}, {0, 0x2c}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}};             // M-Audio's: record, stop in Pro Tools
    Key transport[kTransport] = {{0, 0x59}, {0, 0x5a}, {0, 0x2c}, {0, 0x2c}, {0, 0x5b}};
    static Key valid(int modifiers, int code) { return code >= 0x04 && code <= 0x73 ? Key{uint8_t(modifiers & 15), uint8_t(code)} : Key{0, 0}; }
};

} // namespace ft
