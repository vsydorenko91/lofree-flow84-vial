# QMK + Vial for the Lofree Flow84

[По-русски](docs/RU.md) · [Documentation](docs/README.md) · [Beta 1](https://github.com/vsydorenko91/lofree-flow84-vial/releases/tag/v0.1.0-beta.1)

I wrote this firmware for my first-generation Lofree Flow84 (OE915, BK3635). I wanted to remap the keys in [Vial](https://vial.rocks/) and keep using the keyboard over Bluetooth.

You need a USB cable to change the layout. The keyboard saves your changes, so you can close Vial and use the same layout over USB or Bluetooth LE.

<img src="web/flow84.svg" width="420" alt="Lofree Flow84 with the Bluetooth shortcuts highlighted">

## What works

- All 84 keys are remappable. Windows, Mac and their Fn layers use four of the eight layers.
- USB detects whether to use the Mac or Windows layout. Bluetooth keeps the last USB selection.
- Bluetooth supports three paired devices and reports the battery level. There’s no 2.4 GHz receiver mode.
- Vial supports Mod-Tap, Layer-Tap, Tap Dance, combos and 32 macros sharing 2 KiB. For example, you can set Caps Lock to send Esc on a tap and Ctrl on a hold.
- The white backlight and RGB side lights turn off after 30 seconds on battery. The keyboard sleeps after 10 idle minutes when connected or 3 minutes when disconnected. The first key press wakes it without typing.

<details>
<summary>Other supported features</summary>

- 32 slots each for Tap Dance, combos, key overrides and alternate repeats.
- Adjustable tap and hold timing, Chordal Hold, one-shot keys, Caps Word, Repeat, Auto Shift, Layer Lock, Tri Layer, Space Cadet and Grave Escape.
- Mouse keys, media and system controls, Caps Lock and charging indicators.
- USB NKRO and boot protocol. Bluetooth supports six simultaneous keys plus modifiers.
- Adjustable brightness, breathing, color, speed and lighting effects.
- Low battery shutdown. Connect the cable or move the switch to wake the keyboard after shutdown.

</details>

## Before installing

This is an unofficial beta. I tested pairing, typing and reconnection after updates on one Flow84 with a Mac. I ran short sleep tests with the cable attached. So far I’ve only tested the browser installer and key wake from deep sleep in simulation. I haven’t verified Windows Bluetooth, battery life or a return to factory firmware on hardware.

**The browser installer resets your layout and may erase Bluetooth pairings.** A failed update can leave the keyboard unusable. Read the [recovery notes](docs/RECOVERY.md) first.

## Installation

1. If you already use Vial, back up your layout with **File → Save current layout**. You may need to recreate factory or VIA settings by hand.
2. Close keyboard utilities. Connect one Flow84 with a USB data cable and set the switch to **ON** or **OFF**.
3. Open the [web installer](https://vsydorenko91.github.io/lofree-flow84-vial/) in desktop Chrome. Select **Choose keyboard**, then **Choose bootloader** after the keyboard restarts.
4. Click **Install firmware**. Keep the tab open and the cable connected until the installer confirms the upload.
5. When **Flow84 Vial** appears, open [Vial](https://vial.rocks/) over USB and load your layout. If prompted to unlock the keyboard, hold **Esc + Enter** for five seconds.

There’s also a [mirror](https://lofree-flow84-vial.perkycow8192.chatgpt.site) and an [offline installer](https://github.com/vsydorenko91/lofree-flow84-vial/releases/download/v0.1.0-beta.1/flow84-installer-restore.html) with the firmware included. For updates from an earlier build of this project, the [Python installer](docs/BUILD.md) can transfer your Vial profile automatically.

## Return to stock firmware

**Experimental, only for a Flow84 that originally ran OE915 v2.52.** I haven’t tested the return from Vial on hardware. If you don’t know the original version, stop here.

Save your layout first. In the [USB installer](https://vsydorenko91.github.io/lofree-flow84-vial/#install), select **Restore stock · OE915 v2.52**. Choosing the Vial keyboard requests deletion of Bluetooth pairings **before** the upload. Select the bootloader, then confirm **Restore stock v2.52**. Old settings won’t come back.

The installer fetches the Lofree image from my VIA project and checks its SHA-256. For offline use, save the [original BIN](https://raw.githubusercontent.com/vsydorenko91/lofree-flow-via/364af9ff7e66f384c0010510bded9cb04df95e75/stock/CompxUpgradeBinFile.bin) separately. See [recovery and retry instructions](docs/RECOVERY.md#factory-firmware).

## Bluetooth and shortcuts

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

To turn automatic layout switching back on, assign **Auto layer** to a key in Vial and press it.

## Development

[Vial QMK](https://github.com/vial-kb/vial-qmk) handles key processing and remapping. I didn’t have a compatible BK3635 SDK, so I wrote the board drivers and [Bluetooth LE stack](docs/RADIO.md) from scratch. I kept the [factory USB bootloader](docs/BOOTLOADER.md). The application takes 61.9 KiB, or 69.9 KiB with the update header.

[Build instructions](docs/BUILD.md) · [Tests](docs/TESTING.md) · [Project history](docs/HISTORY.md) · [Issues](https://github.com/vsydorenko91/lofree-flow84-vial/issues)

This is an independent project, unaffiliated with Lofree. The firmware is distributed under [GPL v2](LICENSE). See individual files for SPDX terms and the [third-party notices](licenses/README.md).
