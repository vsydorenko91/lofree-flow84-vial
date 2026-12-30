<h1 align="center">Lofree Flow84 · Vial</h1>
<p align="center">QMK firmware for the original 84-key Flow. Remap in Vial, then type over USB or Bluetooth.</p>
<p align="center"><img src="web/flow84.svg" width="650" alt="Flow84 layout with Fn and the three Bluetooth slot keys highlighted"></p>
<p align="center"><b><a href="https://vsydorenko91.github.io/lofree-flow84-vial/">Install in your browser</a></b> · <a href="https://github.com/vsydorenko91/lofree-flow84-vial/releases/tag/v0.1.0-beta.1">Beta 1 downloads</a> · <a href="https://vial.rocks/">Open Vial</a> · <a href="docs/RU.md">По-русски</a></p>

This is a replacement application built on [Vial QMK](https://github.com/vial-kb/vial-qmk). It has its own Bluetooth LE implementation and uses the keyboard's existing update loader. Once you save a layout, it travels with the keyboard. You can close Vial.

> [!WARNING]
> **Only for the original Lofree Flow84, OE915 / BK3635.** Development and limited hardware testing on one board from the v2.52 family. Other revisions, including V3.00, are unverified. Do not install on Flow Lite, Flow 2, Flow100 or an unidentified board.
>
> This unofficial beta can erase your layout, factory settings and pairings. An interrupted or incompatible update can leave the keyboard unusable. Recovery and a return to factory state are not guaranteed. Read [recovery notes](docs/RECOVERY.md) first.

## Install

If the site is unavailable, [download the offline installer](https://github.com/vsydorenko91/lofree-flow84-vial/releases/download/v0.1.0-beta.1/flow84-installer.html) and open the saved HTML file in desktop Chrome. It includes the same verified firmware.

1. Save your existing layout if possible. In Vial, use **File → Save current layout**. A factory layout or an older VIA profile may need to be recreated. The browser installer starts with defaults.
2. Connect one keyboard by USB data cable, set the switch to **ON** or **OFF** and close keyboard utilities.
3. Open the [installer](https://vsydorenko91.github.io/lofree-flow84-vial/) in desktop Chrome or Edge. Choose the keyboard, then the USB loader that appears after restart. Confirm **Install firmware**. Keep the tab open and cable connected until the loader confirms success.
4. Wait for **Flow84 Vial** to appear. Open [Vial](https://vial.rocks/) over USB and load your saved Vial layout if needed. The definition is built in. To unlock protected edits, hold **Esc + Enter** for five seconds when prompted.

Already running this firmware? The [Python installer](docs/BUILD.md) can back up and restore your Vial profile automatically. Bluetooth bonds are stored separately and may need to be recreated.

## Everyday use

| Switch | USB connected to an active computer | On battery |
|---|---|---|
| BT | Bluetooth while charging | Bluetooth |
| ON | USB | Bluetooth |
| OFF | USB, including updates | Off until the switch moves or a cable is connected |

**Pair a computer.** In Bluetooth mode, tap **Fn + 1**, **2** or **3** to select a slot. Holding the combination for two seconds forgets that slot's previous computer. Open the computer's Bluetooth settings and choose **Flow84 Vial**. Type the displayed code on the number row and press **Enter** within 25 seconds. **Esc** cancels. On macOS, pair in System Settings for automatic reconnection.

Slow blinking means the slot is available. Fast blinking means the keyboard is looking for a saved computer. The light stays on while waiting for the code. After 30 seconds the search switches to brief flashes.

| Shortcut | Action |
|---|---|
| Fn + N / M | Windows / Mac layout |
| Fn + W A S D | Arrow keys |
| Fn + F5 / F6 | Dim / brighten the keys |
| Fn + ← / → | Next side light effect / next hue |
| F7–F12 on Mac | Playback and volume. Hold Fn for function keys |

USB auto mode uses the host's USB requests to recognize a Mac. Bluetooth reuses the most recent USB choice. Assign **Auto layer** in Vial to return to automatic selection. Layers 0/1 are Windows and Fn, 2/3 are Mac and Fn, and 4–7 are available for custom mappings.

## What's included

| Area | Features |
|---|---|
| Layout | All 84 keys, 8 layers, onboard autosave, 32 macros sharing 2 KiB |
| Advanced keys | Mod-Tap, Layer-Tap, Chordal Hold, one-shot keys, tap-hold settings, 32 each of Tap Dance, combos, key overrides and alternate repeats |
| QMK tools | Caps Word, Repeat, Auto Shift, Layer Lock, tri-layer, Space Cadet, Grave Escape, mouse keys, media and system controls |
| Connections | USB NKRO and boot protocol, Bluetooth LE with six-key reports plus modifiers, three remembered computers, passkey pairing, battery level |
| Lighting | White key backlight, breathing, RGB side strip with color, speed and effects, Caps Lock and charge indicators |
| Power | Idle sleep between radio events, backlight timeout after 30 seconds on battery, full sleep after 3 minutes disconnected or 10 minutes connected, low-battery shutdown |

After full sleep, tap a key to wake the board. The wake key is consumed. At empty battery, use the cable or switch. Vial configuration requires USB. There is no separate 2.4 GHz receiver mode.

## Test coverage

The development board paired, typed and reconnected on macOS, including after updates. Short connected sleep tests ran with a cable attached. Key wake from deep sleep has model coverage. Windows Bluetooth, long-term battery life and recovery to factory firmware still need hardware testing. No independent security audit has been performed.

The [tests](tests/) run the ARM image in Unicorn with a simulated board, the Vial protocol and a Bumble Bluetooth peer. The browser tests simulate WebHID. A successful simulation cannot guarantee a successful flash on another board.

[Build and test](docs/BUILD.md) · [Recovery](docs/RECOVERY.md) · [Radio notes in Russian](docs/RADIO.md) · [Report an issue](https://github.com/vsydorenko91/lofree-flow84-vial/issues)

Firmware distributed under [GPL v2](LICENSE). Individual files retain their SPDX terms. See [third-party notices](licenses/README.md). Independent community project, unaffiliated with Lofree.
