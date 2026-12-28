// The mix as the user sees it, for every mixer model: one stereo mix per output pair, every source with level, pan, mute and solo,
// effect sends and returns, the effect, and per-mix master controls. Mix::apply() turns it into the unit's cross-points (through Unit,
// which sends only what changed) and into the gains the engine applies to DAW samples.
// Laws: constant-power pan (M-Audio's: -3.01 dB to each side at centre, R14 recordings); width feeds in the other side (as M-Audio's 8R
// master; our curve); master level, balance, mute and swap are arithmetic on the cross-points, so every model gets them.
#pragma once
#include "ModelTable.h"
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace ft {

class Unit;

struct Mix {
    static constexpr double kOff = -200, kMaxBoost = 12;      // DAW sources may go to +12 dB: the excess is applied to the samples (R14 fader note)
    struct Source { double level = kOff, pan = 0, send = kOff; bool mute = false, solo = false, linked = false; std::string name;
        auto all() const { return std::tie(level, pan, send, mute, solo, linked, name); } };
    struct Output {                                           // one per output pair
        std::vector<Source> sources;                          // the model's mixer inputs without the effect returns, in the model's order
        double level = 0, balance = 0, width = 1, returnLevel = kOff, trimL = 0, trimR = 0;      // trims: CoreAudio's volume controls (M7)
        bool muteL = false, muteR = false, swap = false; std::string name;
        auto all() const { return std::tie(sources, level, balance, width, returnLevel, trimL, trimR, muteL, muteR, swap, name); }
    };
    std::vector<Output> mixes;
    uint8_t program = 0; double fxVolume = 0.25, fxDuration = 0.25, fxFeedback = 0.25; bool sendsAfterFader = true;
    bool inputsOff = false;                                   // the DAW monitors: hardware inputs silent in every mix (plan M11)
    // Every field must be in all(), here and above: a change to a field that is missing would not be sent or announced.
    auto all() const { return std::tie(mixes, program, fxVolume, fxDuration, fxFeedback, sendsAfterFader, inputsOff); }

    static Mix defaults(const Model&);                        // DAW n to output n at 0 dB, the rest silent (F0066)

    // Ready-made setups: they set the sources (level, pan, mute, solo, send), the effect returns and DAW Monitoring;
    // names, masters, links, the effect program and its settings stay. The Matrix's quick setups and the factory scenes.
    enum class Setup { Factory, MacOnly, MacFirstPairEverywhere, Tracking, TrackingWithReverb };
    void setup(const Model&, Setup);
    static std::vector<std::pair<std::string, Setup>> factoryScenes();   // the scenes a unit starts with, by name
    int sourceCount() const { return mixes.empty() ? 0 : int(mixes[0].sources.size()); }
    bool isDaw(const Model& m, int s) const { return s >= m.sourceOfDaw(0) && s < m.sourceOfDaw(0) + m.dawChannels; }
    void clamp(const Model&);                                 // keep every value in range
    void apply(Unit&) const;
    std::vector<float> dawGains(const Model&) const;          // linear gain per DAW channel, 1 or more
};
inline bool operator==(const Mix::Source& a, const Mix::Source& b) { return a.all() == b.all(); }
inline bool operator==(const Mix::Output& a, const Mix::Output& b) { return a.all() == b.all(); }
inline bool operator==(const Mix& a, const Mix& b) { return a.all() == b.all(); }

} // namespace ft
