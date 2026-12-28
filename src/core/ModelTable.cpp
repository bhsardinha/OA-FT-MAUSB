#include "ModelTable.h"
#include <cmath>

namespace ft {

using CS = ControlStyle; using CK = ClockSelect;

// Evidence: 8R F0004 F0040 F0046 F0053-F0058 F0084; Ultra F0031 F0049 F0075 F0082; C400 F0050 F0087-F0089 F0091;
// C600 F0076 F0088 F0092 F0093; latencies F0064 F0107 F0145. USB 1.1 layout: Ultra F0107 F0111. MIDI packet: Ultra F0121, 8R F0152. No-lock rates: the manuals (8R 44.1, the others 48 kHz).
static const Model kModels[] = {
    // id      name                        pid     bcd     control         clock               hwI hwO daw  mixer        sends     fx    ret  hc   btn  pos  trn  knob pwr  met   st  nolock  bus in   bus out  midi
    {"ftu8r", "Fast Track Ultra 8R",      0x2081, 0x0151, CS::Audio1Units, CK::CaptureAlt2,    8, 8, 8, 5, 16, 8,    0, 16,    6,    7,   kNone, kNone, kNone, kNone, kNone, kNone, kNone, 54, 44100, 0, 0, 8,
     {{44100, 88, 88, 48, 48}, {48000, 96, 96, 41, 41}, {88200, 176, 176, 59, 59}, {96000, 192, 192, 61, 61}}, {}},
    {"ultra", "Fast Track Ultra",         0x2080, 0x0151, CS::Audio1Units, CK::CaptureAlt2,    8, 8, 8, 5, 16, 8,    0, 16,    6,    7,   kNone, kNone, kNone, kNone, kNone, kNone, kNone, 54, 48000, 0x3c, 0x3c, 8,
     {{44100, 88, 88, 28, 28}, {48000, 96, 96, 28, 28}, {88200, 176, 176, 43, 43}, {96000, 192, 192, 45, 45}},
     {2, {{44100, 110, 110, 105, 105}, {48000, 120, 120, 109, 109}}}},
    {"c400",  "Fast Track C400",          0x2030, 0x0101, CS::Audio2Units, CK::ClockSelector,  4, 6, 6, 0x40, 12, 6, 0x42, 10, 0x43, 0,   0, 4, 5, kNone, 6, kNone, 0x10, 38, 48000, 0, 0, 0,
     {{44100, 151, 110, 44, 45}, {48000, 165, 120, 44, 45}, {88200, 303, 220, 54, 54}, {96000, 331, 240, 55, 56}}, {}},
    {"c600",  "Fast Track C600",          0x2031, 0x0017, CS::Audio2Units, CK::ClockSelector,  6, 8, 8, 0x40, 16, 8, 0x42, 14, 0x43, 0,   0, 6, 7, 8, 9, 0x0a, 0x10, 50, 48000, 0x0c, 0x30, 0,
     {{44100, 151, 110, 44, 45}, {48000, 165, 120, 44, 45}, {88200, 303, 220, 54, 54}, {96000, 331, 240, 55, 56}}, {}},
    // Fast Track Pro: F0090 F0133 F0135 F0136 F0157 F0159; delays and output margin as M-Audio's driver reports them, F0168, checked with a cable at 44.1 and 48 kHz, F0170; margins
    // 2.25 ms in and 1.56 ms out as Apple's own driver for this unit on macOS 14.8.9: 64 samples make 9.7 ms from input to output through the cable (docs/re/notes/R38-latency.md).
    {"pro",   "Fast Track Pro",           0x2012, 0x0102, CS::None,        CK::None,           4, 4, 4, 0, 0, 0,    0, 0,     0,    0,   kNone, kNone, kNone, kNone, kNone, kNone, kNone, 0, 0, 0, 0, 16,
     {{44100, 99, 69, 70, 70}, {48000, 108, 75, 76, 76}, {88200, 198, 138, 140, 140}, {96000, 216, 150, 156, 156}}, {}, {2, {2, 3}, {4, 5}, true}},
};

const Model* modelTable(size_t& count) { count = sizeof kModels / sizeof *kModels; return kModels; }

const Model* findModel(uint16_t pid) {
    for (auto& m : kModels) if (m.productId == pid) return &m;
    return nullptr;
}

int16_t levelFromDb(double db, double maxDb) {
    if (db > maxDb) db = maxDb;
    if (db < -127.99609375) return kSilence;
    return int16_t(db * 256.0);
}

double gainFromLevel(int16_t level) { return level == kSilence ? 0.0 : std::pow(10.0, level / 256.0 / 20.0); }

} // namespace ft
