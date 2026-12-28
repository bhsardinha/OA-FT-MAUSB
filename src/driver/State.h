// The mix, scenes and settings as property lists: what the driver stores per unit (CoreAudio's storage for plug-ins) and what the panel
// reads and writes through the custom properties. Unknown keys are ignored and missing ones keep their value, so older and newer panels work.
#pragma once
#include "../core/FrontPanel.h"
#include "../core/Mix.h"
#include <CoreFoundation/CoreFoundation.h>

namespace ft {

CFDictionaryRef copyPlist(const Mix&);
void readPlist(CFDictionaryRef, Mix&);                     // only the keys present change

struct Settings { double marginMs = 0; FrontPanel front; StreamMode mode; int alone = 0; };   // marginMs 0 = the model's own margin (F0107); front: C-series only; mode: units with plain streams only; alone 1 or 2: only that analog input is on and both channels carry it, as M-Audio's driver does (MaudioUsbRalfStream::TransferAudio 0x2874)
CFDictionaryRef copyPlist(const Settings&);
void readPlist(CFDictionaryRef, Settings&);

} // namespace ft
