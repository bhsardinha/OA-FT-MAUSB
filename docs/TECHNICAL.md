# Technical guide

- [Mac](#mac): a driver of our own
- [The interface](#channels-depth-and-rate): channels, depth, rate, clock
- [Windows](#windows): M-Audio's driver, repackaged
- [Build from source](#build-from-source)

## Mac

### The parts

| Part | Where it goes | What it does |
|---|---|---|
| `OA FT MAUSB.driver` | `/Library/Audio/Plug-Ins/HAL` | CoreAudio plug-in (AudioServerPlugIn). Talks to the interface over USB and shows it as one device |
| `OA FT MAUSB MIDI.plugin` | `/Library/Audio/MIDI Drivers` | CoreMIDI driver for the interface's MIDI port |
| `OA FT MAUSB.app` | `/Applications` | Control panel. Talks to the driver through CoreAudio properties; the driver works without it |
| Support folder | `/Library/Application Support/OpenAudio/FT MAUSB` | The uninstaller's scripts |

There is no kernel extension or login item. On macOS 13 and older one small system service runs (`modeservice`): those versions let only an administrator switch the Fast Track Pro to its full mode. It does that when a unit arrives, and nothing else. macOS 14 and later do not need it, and it is not started there.

### Why the interface needs a driver

The Fast Track Pro has two USB configurations. In the first one, which macOS chooses, there is 16-bit sound only, playback at 44.1 kHz only, and no S/PDIF input. The second one has everything: two stereo inputs, two stereo outputs, 16 and 24-bit, up to 96 kHz. When the interface is connected, the driver takes it from macOS and selects the second configuration. The uninstaller puts it back in the first.

## Channels, depth and rate

These are the rules of M-Audio's own panel:

- Four stereo pairs can be switched on: outputs 1/2, outputs 3/4, analog in, S/PDIF in. At least one stays on.
- All four on: 16-bit. Two or three: 24-bit, up to 48 kHz. One: 24-bit, up to 96 kHz.
- Inputs 1 and 2 switch separately. With only one of them on, it is on both channels.
- Outputs 3/4 are also the S/PDIF output.
- As it comes on the Mac: 24-bit, everything on but S/PDIF in.

The Mac driver offers 16-bit as a choice too; on Windows the depth follows from the channels, as in M-Audio's panel. macOS shows only the sample rates that are possible with the channels switched on.

## Clock

On the Mac: with **S/PDIF in off**, the interface runs on its own clock and packets have the nominal size. With **S/PDIF in on**, it follows the digital source: the driver measures the source's rate from the size of the packets, sets the Mac's rate to it, and paces the outputs from the input.

On Windows M-Audio's driver does not measure the source: with S/PDIF in on, the interface runs at the source's rate while the driver goes on reporting the one that was set. So our part measures it, from the position of the running stream, and sets the driver to it: our ASIO file while a DAW is open, the panel while none is. Other rates are then refused, and the panel's sample rate buttons are locked.

When its channels change, or when it is connected, the interface starts at 44.1 kHz. M-Audio's driver sends it the chosen rate again when an ASIO program starts, but not when Windows' own sound does. The panel therefore plays a third of a second of silence over ASIO first.

## Latency

From input to output through a cable, on the Mac with the default safety margin, on Windows over ASIO:

| Buffer (samples) | Mac, 44.1 kHz | Mac, 48 kHz | Windows, 44.1 kHz | Windows, 48 kHz |
|---|---|---|---|---|
| 64 | 10.0 ms | 9.7 ms | 8.3 ms | 8.0 ms |
| 128 | | 12.4 ms | | 10.6 ms |
| 256 | | 17.7 ms | 17.0 ms | 16.0 ms |

On the Mac the margin is 2.25 ms on input and 1.56 ms on output. Settings offers 1 to 5 ms instead and shows the round trip that results. When a packet from the interface shows up late, the driver waits for it for up to 1.5 ms before it goes on.

To hear an input with no delay at all, use the Mix knob on the front of the interface.

## The Mac panel

- **Settings:** channels, sample depth, clock, sample rate, safety margin, firmware version (read only), and counters since the interface was connected: dropouts, clipped samples, restarts, clock corrections, late reads and writes. **Copy report** puts them on the clipboard, for an issue.
- **Combine:** joins two or more interfaces into one macOS device.
- **About:** versions.

Input gain, pad, phantom power, the Mix knob and the headphone level are controls on the interface; no software can move them.

## Together with other drivers

On the Mac, M-Audio's own Fast Track Pro driver and this one compete for the same interface: keep one. The installer offers to delete M-Audio's. On Windows, the installer takes the place of M-Audio's own installation for the Fast Track Pro. On both, software for other products stays, and so do the other OpenAudio drivers.

## Windows

Installing, using it and its limits: [Windows guide](WINDOWS.md).

### The parts

Everything is in `C:\Program Files\OpenAudio\OA FT MAUSB`.

| Part | Whose | What it does |
|---|---|---|
| `driver\MAudioFastTrackPro.sys`, `.inf`, `.cat` | M-Audio | the driver: ASIO, Windows sound, MIDI |
| `MAudioFastTrackPro_Asio64.dll`, `x86\MAudioFastTrackPro_Asio.dll` | M-Audio | ASIO for 64-bit and 32-bit programs |
| `DeviceInterface.dll`, `x86\DeviceInterface.dll`, `x86\DriverInterface.exe` | M-Audio | the driver's settings; started when a program needs them |
| `x86\AudioDevMon.exe` | M-Audio | a service that finds the interface when it is plugged in, on any socket |
| `OA FT MAUSB ASIO.dll`, `x86\OA FT MAUSB ASIO.dll` | ours | what audio programs open; passes everything on to M-Audio's ASIO file |
| `OA FT MAUSB.exe` | ours | the control panel; the driver works without it |

M-Audio's files are version 6.1.11 of 2015, unmodified: changing one byte would break the signature, and Windows would refuse the driver. The build stops if one does not have the sum in `src/windows/installer/maudio-6.1.11.sha256`. Left out are M-Audio's panel, its firmware updater and firmware, its driver replacer and its Pro Tools part.

### Buffer size

M-Audio's software keeps two numbers: the size the audio program chose, and the one in the panel. Neither side hears of the other's. Our ASIO file joins them. When a program opens with a size, the panel gets it. When the size changes in the panel, the program is asked to restart its audio, and finds only the new size on offer. A program that does not restart within four seconds keeps its size, and the panel goes back to it. The sound itself does not pass through this file.

### Sample rate and Windows' own sound

Windows mixes the sound of players and browsers at a rate it keeps for itself. When that is not the interface's rate, they stay silent. The panel gives Windows the new rate when you change it, and checks it each time it opens.

### What the installer changes

- It adds the driver to Windows, the service, and the ASIO entries for 64-bit and 32-bit programs.
- It adds the driver's signer, Avid Technology, Inc., to the publishers this PC trusts.
- It installs Microsoft's Visual C++ 2005 libraries when they are missing.
- It removes M-Audio's own installation for the Fast Track Pro if there is one.

The uninstaller takes out everything but Microsoft's libraries.

### USB sockets

The interface is a USB 1.1 device. Connect it to a socket of the computer itself: behind a hub, a change between 44.1 and 48 kHz can shift the samples by a byte, which is heard as loud noise. Some expansion cards and front panels have a hub inside. To see it: Device Manager, View, Devices by connection. The interface should be directly under *USB Root Hub*.

### Windows' rules for older drivers

The driver has a valid signature, of the kind Windows accepted before Microsoft signed drivers itself. Windows 11 is ending that. It watches for a while, and starts to block on PCs where no driver of this kind was used for 30 days, 250 hours of use and three restarts. Each use starts the count again, so an interface that is connected every couple of weeks keeps working. A PC that already blocks refuses the driver. The installer looks for this, says so and opens [Microsoft's page](https://support.microsoft.com/topic/ecd2a78c-750c-415d-93f2-e37302ce0443). It does not change Windows' rules.

## Build from source

The Mac version is built with Xcode 16.2 on macOS 14. C++ and Objective-C++, no dependencies; Python 3 draws the disk image.

```sh
cd src
make installer      # everything, and the disk image in build/installer; installs nothing
make plugcheck      # a test build of the driver with emulated interfaces, run in a test host
```

| Folder | What |
|---|---|
| `src/core` | model table, streaming engine, units: no macOS audio code |
| `src/driver` | the CoreAudio plug-in and its USB transport |
| `src/midi` | the MIDI driver |
| `src/panel` | the control panel |
| `src/emulator` | emulated interfaces for the checks |
| `src/installer` | package, disk image, uninstaller |
| `src/windows` | the Windows panel, ASIO file and installer |

The code is made for the whole Fast Track series. A build runs with real units only the models named in `MODELS` (`src/Makefile`); units of other models are left to macOS. `make check` and `make installcheck` need USB captures and packages that are not in this repository.

The Windows parts are built on a PC with Visual Studio (C++) and Inno Setup 6, from the Mac over SSH: `src/windows/build.sh`, then `src/windows/build-installer.sh FOLDER`, both with the PC's name in `WINDOWS_PC`. `FOLDER` is your own unpacked copy of M-Audio's 6.1.11, which is not in this repository. `panel\build.cmd` and `asio\build.cmd x64` or `x86` build the parts on the PC itself.
