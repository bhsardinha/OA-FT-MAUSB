# Technical guide

## The parts

| Part | Where it goes | What it does |
|---|---|---|
| `OA FT MAUSB.driver` | `/Library/Audio/Plug-Ins/HAL` | CoreAudio plug-in (AudioServerPlugIn). Talks to the interface over USB and shows it as one device |
| `OA FT MAUSB MIDI.plugin` | `/Library/Audio/MIDI Drivers` | CoreMIDI driver for the interface's MIDI port |
| `OA FT MAUSB.app` | `/Applications` | Control panel. Talks to the driver through CoreAudio properties; the driver works without it |
| Support folder | `/Library/Application Support/OpenAudio/FT MAUSB` | The uninstaller's scripts |

There is no kernel extension or login item. On macOS 13 and older one small system service runs (`modeservice`): those versions let only an administrator switch the Fast Track Pro to its full mode. It does that when a unit arrives, and nothing else. macOS 14 and later do not need it, and it is not started there.

## Why the interface needs a driver

The Fast Track Pro has two USB configurations. In the first one, which macOS chooses, there is 16-bit sound only, playback at 44.1 kHz only, and no S/PDIF input. The second one has everything: two stereo inputs, two stereo outputs, 16 and 24-bit, up to 96 kHz. When the interface is connected, the driver takes it from macOS and selects the second configuration. The uninstaller puts it back in the first.

## Channels, depth and rate

These are the rules of M-Audio's own panel:

- Four stereo pairs can be switched on: outputs 1/2, outputs 3/4, analog in, S/PDIF in. At least one stays on.
- All four on: 16-bit. Two or three: 24-bit, up to 48 kHz. One: 24-bit, up to 96 kHz.
- Inputs 1 and 2 switch separately. With only one of them on, it is on both channels.
- Outputs 3/4 are also the S/PDIF output.
- As it comes: 24-bit, everything on but S/PDIF in.

macOS shows only the sample rates that are possible with the channels switched on.

## Clock

With **S/PDIF in off**, the interface runs on its own clock and packets have the nominal size. With **S/PDIF in on**, it follows the digital source: the driver measures the source's rate from the size of the packets, sets the Mac's rate to it, and paces the outputs from the input.

## Latency

From input to output through a cable, with the default safety margin:

| Buffer (samples) | 44.1 kHz | 48 kHz |
|---|---|---|
| 64 | 10.0 ms | 9.7 ms |
| 128 | | 12.4 ms |
| 256 | | 17.7 ms |

The margin is 2.25 ms on input and 1.56 ms on output. Settings offers 1 to 5 ms instead and shows the round trip that results. When a packet from the interface shows up late, the driver waits for it for up to 1.5 ms before it goes on.

To hear an input with no delay at all, use the Mix knob on the front of the interface.

## The panel

- **Settings:** channels, sample depth, clock, sample rate, safety margin, firmware version (read only), and counters since the interface was connected: dropouts, clipped samples, restarts, clock corrections, late reads and writes. **Copy report** puts them on the clipboard, for an issue.
- **Combine:** joins two or more interfaces into one macOS device.
- **About:** versions.

Input gain, pad, phantom power, the Mix knob and the headphone level are controls on the interface; no software can move them.

## Together with other drivers

M-Audio's own Fast Track Pro driver and this one compete for the same interface: keep one. The installer offers to delete M-Audio's. Its software for other products stays, and so do the other OpenAudio drivers.

## Build from source

Built with Xcode 16.2 on macOS 14. C++ and Objective-C++, no dependencies; Python 3 draws the disk image.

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

The code is made for the whole Fast Track series. A build runs with real units only the models named in `MODELS` (`src/Makefile`); units of other models are left to macOS. `make check` and `make installcheck` need USB captures and packages that are not in this repository.
