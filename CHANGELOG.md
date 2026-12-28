# Changelog

## 0.1.1 (2026-12-28)
* macOS 13 and older: the Fast Track Pro is switched to its full mode by a small system service, because these versions let only an administrator do it. Before, the unit stayed in macOS's limited mode there and showed up twice.
* The driver shows the unit only once it is its own.
* Sound no longer damaged when the unit sits behind a high-speed USB hub, as in many older Macs: a metallic ringing in 24-bit with four outputs.
* The installer and the uninstaller stop what is playing before they restart the sound system. On High Sierra a restart while playing could crash the Mac.

## 0.1.0 (2026-12-27)
First version, for the M-Audio Fast Track Pro.
* Audio driver without a kernel extension: 4 outputs, 2 analog inputs and S/PDIF in, 16 and 24-bit, up to 96 kHz; 9.7 ms round trip at 64 samples.
* MIDI driver.
* Control panel: channels, sample depth, clock, sample rate, latency, dropout counters; joins several units into one device.
* Installer that offers to delete M-Audio's own driver, and an uninstaller that gives the unit back to macOS.
