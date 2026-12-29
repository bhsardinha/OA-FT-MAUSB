# OpenAudio FT MAUSB

**Your M-Audio Fast Track Pro, at full quality again. For macOS 10.13 to 15 and Windows 10 and 11.**

Two preamps, four outputs, S/PDIF and MIDI, all powered by one USB cable. But most of it always needed M-Audio's driver, and M-Audio stopped: in 2014 on the Mac, in 2015 on Windows. Connect it to a Mac today and you get 16-bit sound, playback at 44.1 kHz only and no S/PDIF input. So we wrote a new driver for the Mac, and gave M-Audio's last Windows driver a new control panel and an installer for the Windows of today.

<p align="center"><img src="docs/images/panel-pro-settings.png" height="320" alt="The control panel on a Mac with a Fast Track Pro: channels, clock, sample rate and latency"> <img src="docs/images/panel-pro-windows.png" height="320" alt="The control panel on Windows with a Fast Track Pro: channels, clock, sample rate, buffer size and round trip"></p>

<p align="center"><a href="https://github.com/bhsardinha/OA-FT-MAUSB/releases/latest"><b>⬇ Download the latest version</b></a> · free, for Intel Macs and Windows PCs</p>

## What you get back

- **24-bit, up to 96 kHz.** The converters you paid for, not the 16-bit fallback.
- **All the connections.** Four outputs, both analog inputs and S/PDIF, side by side in your DAW.
- **Low latency.** From input to output at 48 kHz with a 64-sample buffer, measured through a cable: 9.7 ms on the Mac, 8.0 ms on Windows.
- **S/PDIF as the clock.** Connect a digital preamp or a guitar processor: the interface locks to it, and its sample rate is followed by itself.
- **MIDI in and out.**
- **A panel that tells you the truth.** Channels, sample depth, clock and the round trip in milliseconds.
- **One installer, and a clean way out.** Nothing to copy by hand, and the uninstaller gives the interface back to the system.

## On the Mac: a new driver

- **Written from scratch.** We studied how M-Audio's driver talks to the interface and wrote new code that speaks the same language.
- **No kernel extension.** The driver is a plug-in of macOS's own sound system. It installs without a restart.
- **Nothing to keep open.** No login item, no menu bar icon. Close the panel and everything keeps working.
- **Volume and mute for every output,** in macOS and in the programs that use them.
- **A counter for every dropout,** and a report to copy when you need help.

## On Windows: M-Audio's driver, repackaged

The Windows version is **not a new driver**. It is an unofficial package around the last one M-Audio released, and this is exactly what is in it:

| | |
|---|---|
| **M-Audio's, unmodified** | driver 6.1.11 from 2015, its ASIO files, and the small programs that keep its settings and find the interface when you plug it in |
| **Ours** | the control panel, the installer, and a thin ASIO file in front of M-Audio's |
| **Microsoft's, unmodified** | the Visual C++ 2005 libraries, installed only when they are missing |
| **Left out** | M-Audio's control panel, its firmware updater and firmware, and its Pro Tools part |

What our part adds:

- **One buffer size.** Change it in the DAW and the panel shows it; change it in the panel and the DAW is asked to follow.
- **Windows' own sound follows.** The panel passes a new sample rate on to Windows, so players and browsers keep playing.
- **S/PDIF sets the rate.** With S/PDIF in on, panel and driver follow the connected device. M-Audio's driver alone does not notice its rate.
- **ASIO for 64-bit and 32-bit programs,** and Windows sound and MIDI, from one installer.

### Limits on Windows

- **No USB hubs.** Connect the interface to a socket of the computer itself. Behind a hub, a change between 44.1 and 48 kHz can turn into **loud noise**.
- **Windows 11 may block the driver one day.** It is signed the way drivers were signed in 2015, and Windows is ending that. Connect the interface every couple of weeks and Windows keeps accepting it. If a PC already blocks it, the installer says so and opens Microsoft's page; this package cannot go around it.
- **The installer is not signed.** Windows warns you, and Smart App Control, where it is on, does not let it run.
- **The sample depth follows the channels:** 24-bit, or 16-bit with all four pairs on. At 88.2 and 96 kHz it records or plays back, not both.
- **One sample rate for the DAW and Windows.** If players go silent or play too slowly, open the panel once.

All of them, with what to do: [Windows guide](docs/WINDOWS.md#limits).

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

**Another Fast Track?** The Ultra 8R, Ultra, C400 and C600 are being prepared for the Mac on the same code. If you own one, [tell us](https://github.com/bhsardinha/OA-FT-MAUSB/issues): your help brings it here sooner.

## Install

### Mac

1. **Download** the disk image (`.dmg`) from the [latest release](https://github.com/bhsardinha/OA-FT-MAUSB/releases/latest).
2. **Disable System Integrity Protection:** start in Recovery mode and run `csrutil disable` in Terminal. The driver is not signed by Apple. It makes the whole Mac less protected.
3. **Run the installer:** Control-click it and choose Open; on macOS 15, double-click it, then System Settings › Privacy & Security › Open Anyway. Quit your audio programs first: the sound stops for a few seconds.
4. **Connect the interface** and choose **Fast Track Pro** in your DAW.

If the installer finds M-Audio's old driver it offers to delete it, and the Mac restarts once. To remove everything, run the Uninstall app from the disk image.

### Windows

1. **Download** the installer (`.exe`) from the [latest release](https://github.com/bhsardinha/OA-FT-MAUSB/releases/latest).
2. **Close your audio programs and run it.** Windows may warn you that it is not signed: choose **More info**, then **Run anyway**. M-Audio's own Fast Track Pro software is removed if it is there.
3. **Connect the interface to a USB socket of the computer,** not to a hub.
4. **Open OA FT MAUSB** from the Start menu. Status must say *Connected*.
5. **In your DAW,** choose the ASIO driver **Fast Track Pro ASIO**. **For players and browsers,** choose the output *M-Audio Fast Track Pro* in Settings › System › Sound.

Step by step, with what to do when something does not work: **[Windows guide](docs/WINDOWS.md)**. To remove everything: Settings › Apps › OpenAudio FT MAUSB.

**You need** a Fast Track Pro, and an Intel Mac with macOS 10.13 to 15 or a 64-bit PC with Windows 10 or 11.

## More

- **[Windows guide](docs/WINDOWS.md):** installing, using it, limits, troubleshooting
- **[Technical guide](docs/TECHNICAL.md):** how it works on each system, channels and latency in detail, building from source
- **[Changelog](CHANGELOG.md)**
- **M-Audio FireWire interface?** See [OpenAudio BeBoB MAFW](https://github.com/bhsardinha/OA-BeBoB-MAFW) and [OpenAudio DICE MAFW](https://github.com/bhsardinha/OA-DICE-MAFW).
- **Questions or a problem?** [Open an issue](https://github.com/bhsardinha/OA-FT-MAUSB/issues).

**Executed by Claude, Imagined and Supervised by Bernardo Sardinha.**

## License and ownership

Free for personal and non-profit use, under [PolyForm Noncommercial 1.0.0](LICENSE), without warranty. An independent project for owners of M-Audio Fast Track hardware, not affiliated with or endorsed by M-Audio, inMusic, Avid or Apple. **None of M-Audio's files are in this repository or in the Mac download. The Windows download holds a few, unmodified; they remain M-Audio's** and the license above does not cover them. See [`NOTICE.md`](NOTICE.md). Part of the [OpenAudio project](https://bhsardinha.github.io/openaudio/).
