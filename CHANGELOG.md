# Changelog

## 0.2.0 (2026-12-28)
The Fast Track Pro on Windows 10 and 11. The Mac version does not change: its download is still 0.1.1.
* One installer around M-Audio's last driver (6.1.11, unmodified): driver, ASIO for 64-bit and 32-bit programs, Windows sound and MIDI. An uninstaller that takes all of it out again.
* New control panel: channels, clock, sample rate, buffer size, round trip.
* One buffer size for the DAW and the panel, whichever changes it.
* Windows' own sound follows the sample rate chosen in the panel, and plays at the right speed after a change of channels.
* With S/PDIF in on, panel and driver follow the sample rate of the connected device; it cannot be changed by hand.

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
