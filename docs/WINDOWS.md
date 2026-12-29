# The Fast Track Pro on Windows

How to install it, how to use it, and what it cannot do. What is inside the package: [README](../README.md#on-windows-m-audios-driver-repackaged). How it works: [Technical guide](TECHNICAL.md#windows).

## You need

- An M-Audio Fast Track Pro and its USB cable
- Windows 10 or 11, 64-bit, on a PC with an Intel or AMD processor
- A free USB socket **on the computer itself**, not on a hub
- An administrator's password, for the installation only

## Install

1. **Download** `OA-FT-MAUSB-….exe` from the [latest release](https://github.com/bhsardinha/OA-FT-MAUSB/releases/latest).
2. **Close your DAW, music players and browser.**
3. **Run the file.** It is not signed, so Windows may say that it protected your PC: choose **More info**, then **Run anyway**. Then allow it to make changes.
4. **Click Next, then Install.** It takes a few seconds. If M-Audio's own Fast Track Pro software is there, it is removed first. Microsoft's libraries are added if they are missing.
5. **Connect the interface** to a USB socket of the computer, if it is not connected yet.
6. **Open OA FT MAUSB** from the Start menu. **Status** must say *Connected*.

Restart only if the installer asks for it. To have the panel on the taskbar, open it, right-click its icon there and choose *Pin to taskbar*; Windows lets no installer do that.

## Use it in a DAW

1. In the audio settings of the program, choose the ASIO driver **Fast Track Pro ASIO**.
2. Choose the sample rate and the buffer size, in the DAW or in the panel: both show the same buffer size. When you change it in the panel, the DAW restarts its audio.
3. Start with a buffer of 128 or 256 samples. Go lower for less delay, higher if you hear clicks.

Turn the **Mix** knob on the front to **PB** to hear only the computer, to **IN** to hear only what is connected to the inputs.

## Use it for Windows' own sound

In Settings › System › Sound, choose the output with **M-Audio Fast Track Pro** in its name. Players and browsers then use it, at the sample rate shown in the panel.

## The panel

| Setting | What it does |
|---|---|
| **Inputs, Outputs** | switches the stereo pairs on and off. Stop the audio first: they are locked while something plays or records. One pair always stays on. Out 3/4 is also the S/PDIF output |
| **Sample depth** | shown, not chosen: 24-bit, or 16-bit when all four pairs are on |
| **Source** | the clock: the interface's own (*Internal*), or the device on S/PDIF when S/PDIF in is on |
| **Sample rate** | 44.1 and 48 kHz; 88.2 and 96 kHz too with a single pair on. With S/PDIF in on it follows the connected device and is locked |
| **Buffer size** | from 64 samples (128 at 88.2 and 96 kHz); **Fine step** for the sizes in between |
| **Round trip** | the delay from input to output with these settings |

You can close the panel; the interface keeps working. Open it after you connect the interface or change the S/PDIF device: it brings the sample rates into line.

## Limits

| Limit | Why | What to do |
|---|---|---|
| **No USB hubs.** Behind one, changing between 44.1 and 48 kHz can turn the sound into **loud noise** | The interface speaks USB 1.1, and its samples can slip out of place behind a hub | Use a socket of the computer. Some expansion cards have a hub inside: [how to see it](TECHNICAL.md#usb-sockets). If it happens, turn your speakers down first, then move the interface to another socket |
| **Windows 11 may block the driver one day** | It is signed the way drivers were signed in 2015. Windows 11 (24H2 and later) is ending that, and starts to block on PCs where no such driver was used for 30 days, 250 hours of use and three restarts | Connect the interface every couple of weeks. If your PC already blocks it, the installer says so and opens [Microsoft's page](https://support.microsoft.com/topic/ecd2a78c-750c-415d-93f2-e37302ce0443). This package cannot go around it |
| **Smart App Control blocks the installer** when it is on | The installer is not signed, and Windows has no exception for one program there | It can only be switched off as a whole: Windows Security › App & browser control. That makes the whole PC less protected, so decide for yourself |
| **Not everything at once** | USB 1.1 cannot carry it. All four pairs: 16-bit. Two or three: 24-bit, up to 48 kHz. One: up to 96 kHz, so there is no recording and playing back together at 88.2 and 96 kHz | Switch on only what the session needs |
| **One sample rate for everything** | The interface runs at one rate at a time, for the DAW and for Windows | If players go silent after a session, open the panel once: it passes the rate on to Windows. Then press play again |
| **A second of noise after switching channels** | The inputs settle when they start in a new setting | Wait a moment before you record |
| **With S/PDIF in on, the connected device sets the sample rate** | The interface then runs on that device's clock. Panel and driver follow it, and no other rate can be chosen | Create the project in your DAW at the rate the panel shows. Set the device's rate before you open the project. Switch S/PDIF in off when you do not use it |
| **No firmware updates** | M-Audio's updater is left out on purpose | Nothing: the interface keeps the firmware it has |

## If something does not work

| What you see | What to do |
|---|---|
| **Status: Not connected** | Try another USB socket of the computer and another cable. Wait a few seconds after connecting |
| **The DAW does not list Fast Track Pro ASIO** | Restart the DAW. If it is still missing, run the installer again |
| **The DAW says the driver cannot start** | Close other programs that use the interface, check the panel for *Connected*, then choose the driver again |
| **Players are silent, the DAW works** | Open the panel, then press play again. Check the output in Settings › System › Sound |
| **An S/PDIF recording is too slow or too fast, or its pitch is wrong** | The project is not at the device's sample rate: create it at the rate the panel shows |
| **Clicks after the S/PDIF device changed its rate** | Change the buffer size in the panel and back, or open the project again |
| **Music from Windows plays too slowly** | Stop it, open the panel, then press play again |
| **Channel buttons do nothing** | Something is streaming. Stop the audio in the DAW or close it |
| **88.2 and 96 kHz are grey** | Leave only one stereo pair switched on |
| **Clicks and dropouts** | Choose a larger buffer. Connect the interface straight to the computer |
| **Loud noise** | Turn the speakers down, disconnect the interface, connect it straight to the computer |
| **"Windows refused the driver"** | See *Windows 11 may block the driver one day* above |

Still not working? [Open an issue](https://github.com/bhsardinha/OA-FT-MAUSB/issues) with your Windows version, the DAW and a picture of the panel.

## Remove it

Settings › Apps › Installed apps › **OpenAudio FT MAUSB** › Uninstall. It takes out the driver, its service, the ASIO entries and the panel. Microsoft's libraries stay, because other programs may use them.
