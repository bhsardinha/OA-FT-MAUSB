# OpenAudio FT MAUSB

**Your M-Audio Fast Track Pro, at full quality on your Mac. One download, macOS 10.13 to 15.**

Two preamps, four outputs, S/PDIF and MIDI, all powered by one USB cable. But connect it to a Mac today and you get a fraction of it: 16-bit sound, playback at 44.1 kHz only, no S/PDIF input. The rest always needed M-Audio's driver, and that one stopped in 2014. So we wrote a new one.

<p align="center"><img src="docs/images/panel-pro-settings.png" width="720" alt="The control panel with a Fast Track Pro: channels, clock, sample rate and latency"></p>

<p align="center"><a href="https://github.com/bhsardinha/OA-FT-MAUSB/releases/latest"><b>⬇ Download the latest version</b></a> · free, for Intel Macs</p>

## What you get back

- **24-bit, up to 96 kHz.** The converters you paid for, not the 16-bit fallback.
- **All the connections, in one device.** Four outputs, both analog inputs and S/PDIF, side by side in your DAW.
- **Low latency.** 9.7 ms from input to output at 48 kHz with a 64-sample buffer, measured through a cable.
- **S/PDIF as the clock.** Connect a digital preamp or a guitar processor: the interface locks to it, and the Mac follows its sample rate.
- **MIDI in and out.**
- **Volume and mute for every output,** in macOS and in the programs that use them.

## Built for the macOS of today

- **No kernel extension.** The driver is a plug-in of macOS's own sound system. It installs without a restart, and if something goes wrong in it, the sound stops, not your Mac.
- **Written from scratch.** We studied how M-Audio's driver talks to the interface and wrote new code that speaks the same language.
- **Nothing in the background.** No agent, no helper, no login item. Close the panel and everything keeps working.
- **A panel that tells you the truth.** Channels, sample depth, clock and lock, the real round trip in milliseconds, and a counter for every dropout.
- **A clean installer.** It finds M-Audio's old driver and offers to delete it. The uninstaller gives the interface back to macOS.

## Choose what matters

The Fast Track Pro speaks USB 1.1, which cannot carry everything at the highest quality at once. You switch on what the session needs, and the panel shows what fits:

| Stereo pairs switched on | Highest quality | Good for |
|---|---|---|
| All four: outputs 1/2 and 3/4, analog in, S/PDIF in | 16-bit, 48 kHz | everything connected |
| Two or three | **24-bit, 48 kHz** | recording and mixing; how it comes set |
| One | **24-bit, 96 kHz** | a stereo recording, or playback only |

## The interface

| | **Fast Track Pro** |
|---|---|
| Channels | 4 in / 4 out |
| Analog | 2 inputs with preamps, 4 outputs, headphones |
| Digital | S/PDIF in and out |
| Sample rates | 44.1, 48, 88.2 and 96 kHz |
| MIDI | ✓ |

**Another Fast Track?** The Ultra 8R, Ultra, C400 and C600 are being prepared on the same code. If you own one, [tell us](https://github.com/bhsardinha/OA-FT-MAUSB/issues): your help brings it here sooner.

## Install

1. **Download** the disk image from the [latest release](https://github.com/bhsardinha/OA-FT-MAUSB/releases/latest).
2. **Disable System Integrity Protection:** start in Recovery mode and run `csrutil disable` in Terminal. The driver is not signed by Apple. It makes the whole Mac less protected.
3. **Run the installer:** Control-click it and choose Open; on macOS 15, double-click it, then System Settings › Privacy & Security › Open Anyway. Quit your audio programs first: the sound stops for a few seconds.
4. **Connect the interface** and choose **Fast Track Pro** in your DAW.

If the installer deletes M-Audio's old driver, the Mac restarts once. To remove everything, run the Uninstall app from the disk image.

**You need** a Fast Track Pro and an Intel Mac with macOS 10.13 to 15.

## More

- **[Technical guide](docs/TECHNICAL.md):** how the driver works, channels and latency in detail, building from source
- **[Changelog](CHANGELOG.md)**
- **M-Audio FireWire interface?** See [OpenAudio BeBoB MAFW](https://github.com/bhsardinha/OA-BeBoB-MAFW) and [OpenAudio DICE MAFW](https://github.com/bhsardinha/OA-DICE-MAFW).
- **Questions or a problem?** [Open an issue](https://github.com/bhsardinha/OA-FT-MAUSB/issues).

**Executed by Claude, Imagined and Supervised by Bernardo Sardinha.**

## License and ownership

Free for personal and non-profit use, under [PolyForm Noncommercial 1.0.0](LICENSE), without warranty. An independent project for owners of M-Audio Fast Track hardware, not affiliated with or endorsed by M-Audio, inMusic, Avid or Apple. **None of M-Audio's files are in this repository or in the download**; see [`NOTICE.md`](NOTICE.md). Part of the [OpenAudio project](https://bhsardinha.github.io/openaudio/).
