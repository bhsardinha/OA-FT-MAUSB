#include "Mix.h"
#include <algorithm>
#include <cmath>

namespace ft {

static double gain(double db) { return db <= -127.99 ? 0 : std::pow(10, db / 20); }

Mix Mix::defaults(const Model& m) {
    Mix x; if (m.isPlain()) { x.mixes.resize(size_t(m.dawChannels / 2)); return x; }     // volume and mute of each output pair, applied to the samples
    const int sources = m.mixerInputs - (m.returnsUnit ? 0 : 2);
    for (int o = 0; o < m.mixerOutputs / 2; o++) {
        Output out; out.sources.resize(size_t(sources));
        for (int c = 0; c < 2; c++) { Source& s = out.sources[size_t(m.sourceOfDaw(2 * o + c))]; s.level = 0; s.pan = c ? 1 : -1; }
        for (int s = 0; s + 1 < sources; s += 2) out.sources[size_t(s)].linked = x.isDaw(m, s);   // the Mac's pairs are stereo; inputs start mono
        x.mixes.push_back(out);
    }
    for (int s = 0; s < sources; s++) for (auto& o : x.mixes) if (o.sources[size_t(s)].level <= kOff && x.isDaw(m, s)) o.sources[size_t(s)].pan = s % 2 ? 1 : -1;
    return x;
}

void Mix::setup(const Model& m, Setup what) {
    const Mix d = defaults(m); const int n = sourceCount(); const int daw0 = m.sourceOfDaw(0);
    for (size_t p = 0; p < mixes.size(); p++) {
        auto& o = mixes[p];
        for (int s = 0; s < n; s++) {
            auto& x = o.sources[size_t(s)]; x.mute = false; x.solo = false;
            const bool daw = isDaw(m, s), firstPair = s == daw0 || s == daw0 + 1;
            const bool linked = !daw && (s % 2 ? s > 0 && o.sources[size_t(s - 1)].linked : s + 1 < n && x.linked);
            switch (what) {
            case Setup::Factory: case Setup::MacOnly:
                x.level = p < d.mixes.size() ? d.mixes[p].sources[size_t(s)].level : kOff; x.pan = p < d.mixes.size() ? d.mixes[p].sources[size_t(s)].pan : 0; break;
            case Setup::MacFirstPairEverywhere:
                x.level = firstPair ? 0 : kOff; if (daw) x.pan = (s - daw0) % 2 ? 1 : -1; break;
            case Setup::Tracking: case Setup::TrackingWithReverb:              // every input, and the Mac's first pair, in every mix
                x.level = !daw || firstPair ? 0 : kOff;
                x.pan = daw ? ((s - daw0) % 2 ? 1 : -1) : linked ? (s % 2 ? 1 : -1) : 0; break;
            }
        }
        o.returnLevel = what == Setup::TrackingWithReverb ? -6 : kOff;
    }
    if (!mixes.empty()) for (int s = 0; s < n; s++) mixes[0].sources[size_t(s)].send = what == Setup::TrackingWithReverb && !isDaw(m, s) ? -12 : kOff;   // one send per source
    inputsOff = what == Setup::MacOnly;
}

std::vector<std::pair<std::string, Mix::Setup>> Mix::factoryScenes() {
    return {{"Factory", Setup::Factory}, {"Mac only", Setup::MacOnly}, {"Mac 1/2 everywhere", Setup::MacFirstPairEverywhere},
            {"Tracking", Setup::Tracking}, {"Tracking with reverb", Setup::TrackingWithReverb}};
}

void Mix::clamp(const Model& m) {
    auto lim = [](double v, double a, double b) { return std::isfinite(v) ? std::max(a, std::min(b, v)) : a; };
    for (auto& o : mixes) {
        for (size_t s = 0; s < o.sources.size(); s++) {
            Source& x = o.sources[s]; x.level = lim(x.level, kOff, isDaw(m, int(s)) ? kMaxBoost : 0); x.pan = lim(x.pan, -1, 1); x.send = lim(x.send, kOff, 0);
        }
        o.level = lim(o.level, kOff, 0); o.trimL = lim(o.trimL, kOff, 0); o.trimR = lim(o.trimR, kOff, 0); o.balance = lim(o.balance, -1, 1); o.width = lim(o.width, 0, 1); o.returnLevel = lim(o.returnLevel, kOff, 0);
    }
    fxVolume = lim(fxVolume, 0, 1); fxDuration = lim(fxDuration, 0, 1); fxFeedback = lim(fxFeedback, 0, 1); program = std::min<uint8_t>(program, 7);
}

std::vector<float> Mix::dawGains(const Model& m) const {
    std::vector<float> g(size_t(m.dawChannels), 1.f);
    for (int c = 0; c < m.dawChannels; c++) for (auto& o : mixes) g[size_t(c)] = std::max(g[size_t(c)], float(gain(std::max(0.0, o.sources[size_t(m.sourceOfDaw(c))].level))));
    return g;
}

} // namespace ft
