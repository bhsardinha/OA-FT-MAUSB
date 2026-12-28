// Mix::apply: the mix as cross-points, sends, returns and effect, through Unit (which sends only what changed).
// Kept apart from Mix.cpp so the panel can use the mix model without the unit.
#include "Mix.h"
#include "Unit.h"
#include <algorithm>
#include <cmath>

namespace ft {

static double gain(double db) { return db <= -127.99 ? 0 : std::pow(10, db / 20); }
static double db(double g) { return g <= 0 ? Mix::kOff : 20 * std::log10(g); }

void Mix::apply(Unit& u) const {
    const Model& m = u.model(); const auto boost = dawGains(m); std::vector<double> send(size_t(sourceCount()), 0);
    for (size_t p = 0; p < mixes.size(); p++) {
        const Output& o = mixes[p]; bool anySolo = false; for (auto& s : o.sources) anySolo = anySolo || s.solo;
        const double master = gain(o.level), outL = (o.muteL ? 0 : master * gain(o.trimL)) * std::min(1.0, 1 - o.balance), outR = (o.muteR ? 0 : master * gain(o.trimR)) * std::min(1.0, 1 + o.balance);
        const double cross = (1 - o.width) / (1 + o.width);                                   // 0 at full width, 1 at mono
        for (size_t s = 0; s < o.sources.size(); s++) {
            const Source& x = o.sources[s]; const bool daw = isDaw(m, int(s));
            bool on = !x.mute && !(anySolo && !x.solo) && !(inputsOff && !daw);
            double g = on ? gain(x.level) : 0;
            if (daw) g /= boost[size_t(s - size_t(m.sourceOfDaw(0)))];                       // the samples carry the boost
            const double a = (x.pan + 1) * M_PI / 4, l = g * std::cos(a), r = g * std::sin(a);   // constant power
            double toL = l + cross * r, toR = r + cross * l;
            if (o.swap) std::swap(toL, toR);
            u.setMix(int(s), int(2 * p), db(toL * outL)); u.setMix(int(s), int(2 * p + 1), db(toR * outR));
            if (p == 0) send[s] = gain(x.send) * (sendsAfterFader ? g : (x.mute ? 0 : 1)) * (daw ? boost[size_t(s - size_t(m.sourceOfDaw(0)))] : 1);
        }
        if (m.returnsUnit) { if (p < 2) { u.setReturn(int(2 * p), db(gain(o.returnLevel) * outL)); u.setReturn(int(2 * p + 1), db(gain(o.returnLevel) * outR)); } }
        else {                                                                                // C-series: the returns are two more mixer inputs
            const double r = gain(o.returnLevel); const int fl = m.sourceOfReturn(0), fr = m.sourceOfReturn(1);
            u.setMix(fl, int(2 * p), db(r * outL)); u.setMix(fr, int(2 * p), kOff); u.setMix(fl, int(2 * p + 1), kOff); u.setMix(fr, int(2 * p + 1), db(r * outR));
        }
    }
    for (size_t s = 0; s < send.size(); s++) u.setSend(int(s), db(std::min(1.0, send[s])));
    u.setEffect(program, fxVolume, fxDuration, fxFeedback);
}

} // namespace ft
