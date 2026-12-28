#!/bin/bash
# aggcheck.sh [extra]: the series of aggcheck runs, about 100 s (extra: can the extra latency setting line up a resampled unit? about 70 s), one after the other (they share the units). Run it inside a trial (ask the owner first):
#   make driver clients UNITS="ultra:cable:room:ppm100 ftu8r:cable:room:ppm100 c400:cable:room:ppm-100" && ./driver/trial.sh 0 ./driver/aggcheck.sh
# The 8R and the Ultra have the same clock error, as if joined by S/PDIF; the C400 runs 200 ppm slower.
cd "$(dirname "$0")/.."; A=./build/aggcheck; R="Fast Track Ultra 8R"; U="Fast Track Ultra"; C="Fast Track C400"
# aggcheck.sh lineup: the setting's right sign, and nearly equal clocks. Build with UNITS="ultra:cable:room:ppm105 ftu8r:cable:room:ppm100 c400:cable:room:ppm-100 c600:cable:room:ppm100"
S="Fast Track C600"
for n in "Ultra 8R" "C400" "Fast Track Ultra (em"; do ./build/mixclient "$n" recall Factory; done; sleep 1
if [ "${1:-}" = main ]; then       # the same build: hold the clock unit back by the resampler's 48 samples
    $A "$R" "$C" 48000 128 8 127 48 48 main
    $A "$R" "$U" 48000 128 8 127 48 48 main
    $A "$U" "$R" 96000 64 8 127 48 48 main
    exit
fi
if [ "${1:-}" = lineup ]; then
    ./build/mixclient C600 recall Factory; sleep 1
    $A "$R" "$C" 48000 128 7 127 -40 -56   # other slower
    $A "$R" "$C" 48000 128 7 127 -40 -56   # the next start
    $A "$R" "$C" 96000 256 7 127 -40 -56
    $A "$R" "$C" 44100 64 7 127 -40 -56
    $A "$C" "$R" 48000 128 7 127 -56 -40   # other faster
    $A "$R" "$U" 48000 128 7 127           # other 5 ppm faster
    $A "$U" "$R" 48000 128 7 127           # other 5 ppm slower
    $A "$R" "$S" 48000 128 7 127           # the same clock, resampled all the same
    $A "$R" "$S" 48000 128 7 127           # again
    exit
fi
if [ "${1:-}" = extra ]; then
    $A "$R" "$U" 48000 128 4 off           # one clock, no resampling: 0.3 apart
    $A "$R" "$U" 48000 128 4 off 40 56     # does the setting move anything?
    $A "$R" "$U" 48000 128 4 off 40 56 set
    $A "$R" "$C" 48000 128 7 127           # resampled: 40 and 56 apart
    $A "$R" "$C" 48000 128 7 127 40 56     # lined up?
    $A "$R" "$C" 48000 128 7 127 40 56     # at the next start too?
    $A "$R" "$C" 48000 128 7 127 40 56 set
    $A "$R" "$C" 96000 256 7 127 40 56
    $A "$R" "$C" 44100 64 7 127 40 56
    $A "$C" "$R" 48000 128 7 127           # the other way round: is it the same 40 and 56?
    exit
fi
$A "$R" "$C" 48000 128 25 127      # free-running, compensated: the main case
$A "$R" "$C" 48000 128 12 off      # the same without compensation: must go wrong, or the measurement is blind
$A "$R" "$U" 48000 128 8 off       # one clock: "locked"
$A "$R" "$U" 48000 128 8 off       # again: is the alignment the same at every start?
$A "$R" "$C" 48000 128 8 127
$A "$R" "$C" 48000 64 8 127
$A "$R" "$C" 48000 512 8 127
$A "$R" "$C" 44100 128 8 127
$A "$R" "$C" 96000 256 8 127
