# Notice: ownership and third-party material

## What this project is for

OpenAudio FT MAUSB is an independent, non-commercial project. Its only purpose is to let **people who already own an M-Audio Fast Track interface** keep using it on newer Intel Macs. It does nothing without that hardware. It is not for sale.

## What belongs to M-Audio

The original Fast Track software (drivers, control panels, installers), the interfaces' firmware and the manuals are the property of M-Audio / inMusic Brands, Inc. and their licensors. This project claims no rights in any of it.

**None of those files are in this repository or in the disk image.** The driver, the MIDI driver, the control panel and the installer are new code. The installer knows the names of M-Audio's own driver files, only to offer to delete them. Nothing here writes to the interface's firmware.

## How it was made

M-Audio's driver was studied, by reading it and by watching it work with a Fast Track Pro, to learn how the interface is spoken to over USB. That is what makes the two work together; the code is this project's own.

## What the license covers

The [PolyForm Noncommercial License 1.0.0](LICENSE) covers this project's own work.

## References

USB requests were checked against the Linux ALSA project's `snd-usb-audio`. The projects ghostbox-revenant, Edirol-UA25-macOS and xone4d-mac-driver showed that USB audio drivers of this kind can work on macOS without a kernel extension. None of their code is included here.

## Not affiliated

Not made, endorsed or supported by M-Audio, inMusic, Avid or Apple. All names are trademarks of their owners.
