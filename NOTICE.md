# Notice: ownership and third-party material

## What this project is for

OpenAudio FT MAUSB is an independent, non-commercial project. Its only purpose is to let **people who already own an M-Audio Fast Track interface** keep using it on newer Intel Macs and Windows PCs. It does nothing without that hardware. It is not for sale.

## What belongs to M-Audio

The original Fast Track software (drivers, control panels, installers), the interfaces' firmware and the manuals are the property of M-Audio / inMusic Brands, Inc. and their licensors. This project claims no rights in any of it.

**None of those files are in this repository or in the Mac disk image.** On the Mac the driver, the MIDI driver, the control panel and the installer are new code. The installer knows the names of M-Audio's own driver files, only to offer to delete them.

**The Windows installer does hold files of M-Audio's**, from the last driver it released for the Fast Track Pro (6.1.11, 2015), byte for byte as M-Audio signed them:

| File | What it is |
|---|---|
| `MAudioFastTrackPro.sys`, `.inf`, `.cat` | the driver |
| `MAudioFastTrackPro_Asio64.dll`, `MAudioFastTrackPro_Asio.dll` | ASIO for 64-bit and 32-bit programs |
| `DeviceInterface.dll`, `DriverInterface.exe` | the way to the driver's settings |
| `AudioDevMon.exe` | the service that finds the interface when it is plugged in |

They are there so that owners of the interface can install everything in one step. They remain the property of their owners, this project claims nothing in them, and its license does not cover them. Their SHA-256 sums are in [`src/windows/installer/maudio-6.1.11.sha256`](src/windows/installer/maudio-6.1.11.sha256). Microsoft's Visual C++ 2005 libraries are in the installer too, unmodified, for PCs where they are missing.

M-Audio's control panel, firmware updater and firmware are left out. Nothing here writes to the interface's firmware.

## How it was made

M-Audio's drivers were studied, by reading them and by watching them work with a Fast Track Pro, to learn how the interface is spoken to over USB and how the Windows driver is given its settings. That is what makes the parts work together; the code in this repository is this project's own.

## What the license covers

The [PolyForm Noncommercial License 1.0.0](LICENSE) covers this project's own work. The panel's font on Windows is Inter, under the [SIL Open Font License](src/windows/panel/Inter-LICENSE.txt).

## References

USB requests were checked against the Linux ALSA project's `snd-usb-audio`. The projects ghostbox-revenant, Edirol-UA25-macOS and xone4d-mac-driver showed that USB audio drivers of this kind can work on macOS without a kernel extension. None of their code is included here.

## Not affiliated

Not made, endorsed or supported by M-Audio, inMusic, Avid, Apple or Microsoft. All names are trademarks of their owners.
