# SC Screens

Two 3.5" touch screens that show live Star Citizen data next to your monitor: speed, fuel, shields, ship systems, quantum travel, the tracked contract and your pilot. They only show data; they control nothing in the game.

You need Star Citizen 5.0 or newer on a Windows PC, one or two **ESP32-3248S035C** boards (3.5", capacitive touch, the C at the end matters), and 2.4 GHz Wi-Fi on the same network as the PC.

Download both files from the newest **SC Screens** release on the [releases page](https://github.com/turkey415/t-display-progs/releases).

## 1. The PC

1. In the game, turn on **Game Telemetry** in Options > Comms, FOIP, VR & Head Tracking, then restart the game.
2. Run `SC-Screens.exe`. It isn't signed, so Windows may say "Windows protected your PC": **More info > Run anyway**.
3. If the firewall asks, allow it on **private** networks.
4. The window shows this PC's address. Keep that address from changing: reserve it for the PC in your router.
5. Tick **Start with Windows** if you want it there every time. Keep the `.exe` where it is after that.

## 2. Flash a screen (once)

`CYD35_SC-full.bin` goes to address `0x0` over a USB data cable. In Chrome or Edge, <https://espressif.github.io/esptool-js/> does it without installing anything. Or:

    esptool --chip esp32 write-flash 0x0 CYD35_SC-full.bin

This erases what was on the screen, its Wi-Fi settings included.

## 3. Set a screen up

Do one screen at a time, because both make a hotspot with the same name.

1. Power it. It shows a hotspot called **SC-Screen-Setup**; join it from a phone (or go to `192.168.4.1`).
2. **Configure WiFi**: pick your network, type its password, type the PC's address as the Star Citizen PC, and `L` or `R` for the left or right screen.
3. Save. It restarts and connects.

**L** stays on Flight. **R** shows Systems, and Quantum during a jump. Tap a tab to change the page; the screen remembers it. Hold a finger on the screen for 3 seconds to open the setup again.

There are four looks: a ship MFD (the default), an old terminal in green or amber, and a plain one. Change it on the same setup page.

Tick **Show a test flight** in the PC app to try the screens without the game.

## If something is wrong

| The screen or the app says | Do this |
| --- | --- |
| No answer from the PC | Is SC Screens running? Is the address right? Is the firewall allowing it on this network? |
| Waiting for Star Citizen, with the game running | Turn on Game Telemetry and restart the game |
| Star Citizen not found | **Pick the game folder** in the app |

The Load page needs [csr](https://github.com/turkey415/csr) on the PC; without it that page stays empty.

## Privacy and terms

The app reads the game's telemetry on this PC and answers only devices on your own network. It leaves out your player name and balance. The telemetry passphrase never leaves the PC. Free, fan-made, not for sale, and not affiliated with Cloud Imperium Games.

`sc_telemetry.py` and `tools/display_bridge.py` are copies from [csr](https://github.com/turkey415/csr) (MIT, see `LICENSE-csr`); change them there first.
