// Several units as one macOS device (R23, D23): what the Combine page and combinectl make, read back and watch. macOS's own aggregate device does the
// audio; this file knows only how it must be set up (docs/re/notes/R23-aggregate.md).
#pragma once
#include "Link.h"
#include <string>
#include <vector>

namespace ft {

struct Combined {
    std::string name = "FT Combined";
    std::vector<std::string> units;          // device UIDs; the first is the clock unit, and its channels come first
    bool joined = false;                     // true: the others take their clock from an S/PDIF cable; false: macOS resamples them
    bool whole = true;                       // read back: every unit but the clock unit has the same drift setting (false: edited elsewhere)
    bool exists() const { return !units.empty(); }
    bool operator==(const Combined& o) const { return name == o.name && units == o.units && joined == o.joined && whole == o.whole; }
};

enum class UnitState { Fine, Gone, Silent, Searching, InternalClock, OtherRate };

CFDictionaryRef copyDescription(const Combined&);                    // for macOS; the caller releases it
Combined readDescription(CFTypeRef);                                 // empty when it is none
Combined madeCombined(Link&);                                        // the one that exists now, or empty
bool makeCombined(Link&, const Combined&);                           // takes the place of the one that exists; may take a few seconds: not on the main thread
bool removeCombined(Link&);
UnitState stateOf(Link&, const Combined&, size_t unit);

} // namespace ft
