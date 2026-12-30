<h1 align="center">Lofree Flow84 · QMK + Vial</h1>
<p align="center"><a href="https://vsydorenko91.github.io/lofree-flow84-vial/"><img src="docs/banner.svg" width="100%" alt="Your layout. Unplugged. Flow84 QMK and Vial. 84 keys, 8 layers and 3 Bluetooth devices."></a></p>
<p align="center"><b><a href="https://vsydorenko91.github.io/lofree-flow84-vial/">Install in your browser</a></b> · <a href="https://github.com/vsydorenko91/lofree-flow84-vial/releases/download/v0.1.0-beta.1/flow84-installer.html">Offline installer</a> · <a href="https://github.com/vsydorenko91/lofree-flow84-vial/releases/tag/v0.1.0-beta.1">Beta 1 downloads</a> · <a href="https://vial.rocks/">Open Vial</a> · <a href="docs/RU.md">По-русски</a></p>

**Make your Flow84 remember how you type.** Turn Caps Lock into Esc and Ctrl, put a favorite shortcut under your thumb, then unplug the cable. Your layout stays on the keyboard, even when you switch computers.

Free, open-source firmware for the **original Lofree Flow84 (OE915)**. Set it up in [Vial](https://vial.rocks/) over USB, close the app and type over USB or Bluetooth LE.

## Try it before you flash

[Explore the keyboard and try Mod-Tap in your browser](https://vsydorenko91.github.io/lofree-flow84-vial/#features). The demo works without connecting a keyboard. These are examples you can set up in Vial.

| What you want | What to set up |
|---|---|
| Escape and Control within reach | **Mod-Tap** on Caps Lock. Tap for Esc, hold for Ctrl. |
| A navigation layer under your thumb | **Layer-Tap** on Space. Tap for a space, hold to turn letters into arrows. |
| A whole shortcut on one key | **32 macros** sharing 2 KiB. Type a text snippet or run a sequence of shortcuts. |
| Two actions from a single key | **Tap Dance** for a single or double tap. Use **combos** to trigger commands with two keys together. |

## Already built in

- **Three Bluetooth slots.** Tap Fn + 1, 2 or 3 to switch devices. Hold for two seconds to replace a pairing. Your computer can display the battery level.
- **Mac and Windows layouts.** USB detects the host layout automatically. Bluetooth remembers the last USB selection. Switch manually with Fn + N for Windows or Fn + M for Mac.
- **All 84 keys, 8 layers.** Layers 0–3 handle Mac, Windows and their Fn keys. Four more are free for your own layouts. Changes save automatically.
- **White backlight and RGB side lights.** Choose brightness, breathing, color, speed and effects. On battery the lights turn off after 30 seconds.
- **Sleep and wake.** The keyboard sleeps after 3 minutes disconnected or 10 idle minutes connected. The first tap wakes it without typing.

<details>
<summary>More QMK and Vial features</summary>

- 32 slots each for Tap Dance, combos, key overrides and alternate repeats.
- Adjustable tap and hold timing, Chordal Hold, one-shot keys, Caps Word, Repeat, Auto Shift, Layer Lock, Tri Layer, Space Cadet and Grave Escape.
- Mouse keys, media and system controls, Caps Lock and charging indicators.
- USB NKRO and boot protocol. Bluetooth LE supports six simultaneous keys plus modifiers and passkey pairing.
- Power saving between Bluetooth events and automatic shutdown on low battery. Use the cable or switch to wake the board after shutdown.

</details>

## Install

> **For the original Lofree Flow84 (OE915 / BK3635).** This unofficial beta can erase your settings and pairings. A failed update can leave the keyboard unusable. Read the [recovery notes](docs/RECOVERY.md) before flashing.

Open the [web installer](https://vsydorenko91.github.io/lofree-flow84-vial/) in desktop Chrome. If it’s unavailable, use the [mirror](https://lofree-flow84-vial.perkycow8192.chatgpt.site). For offline use, [download flow84-installer.html](https://github.com/vsydorenko91/lofree-flow84-vial/releases/download/v0.1.0-beta.1/flow84-installer.html). It includes the firmware and runs locally in desktop Chrome. No server, extensions or separate firmware file required.

1. Save your existing layout if possible. In Vial, use **File → Save current layout**. A factory layout or an older VIA profile may need to be recreated. The browser installer starts with defaults.
2. Connect one keyboard by USB data cable, set the switch to **ON** or **OFF** and close keyboard utilities.
3. Click **Choose keyboard** and select your Flow84, then the USB loader that appears after restart. Confirm **Install firmware**. Keep the tab open and cable connected until the loader confirms success.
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

To turn automatic layout switching back on, assign **Auto layer** to a key in Vial and press it.

## Built for the BK3635

I didn’t have access to a compatible SDK for the BK3635 chip, so I wrote the Flow84 hardware support from scratch. That meant getting the key matrix, USB, lights, flash storage, sleep and wake working on the board. I kept the factory bootloader so you can still install updates over USB.

**I wrote the Bluetooth LE stack for this keyboard.** It runs on the keyboard and handles the radio, connection timing, passkey pairing, reconnection, battery reporting and wireless key presses. [How I got Bluetooth working](docs/RADIO.md).

[Vial QMK](https://github.com/vial-kb/vial-qmk) handles key processing and remapping. I use [micro-ecc and tiny-AES-c](licenses/README.md) for cryptographic operations. The build needs neither a vendor SDK nor a copy of the factory firmware.

The complete application fits in **61.9 KiB**, including USB and Bluetooth. The [downloadable image](docs/UPDATE.md) is 69.9 KiB including the update header.

[How I kept the factory bootloader](docs/BOOTLOADER.md) · [Project history](docs/HISTORY.md) · [All documentation](docs/README.md)

## What's been tested

[54 firmware tests and 6 browser scenarios](docs/TESTING.md) cover everything from saved layouts to pairing and USB transfers in simulation.

Pairing, typing and reconnecting after updates were tested on one Flow84 with a Mac. Short sleep tests ran with the cable attached. Key wake from deep sleep and the browser installer were tested in simulation. Windows Bluetooth, battery life and factory rollback still need hardware testing.

Vial configuration requires USB. There’s no separate 2.4 GHz receiver mode.

[Build and test](docs/BUILD.md) · [Recovery](docs/RECOVERY.md) · [Bluetooth LE](docs/RADIO.md) · [Report an issue](https://github.com/vsydorenko91/lofree-flow84-vial/issues)

Firmware distributed under [GPL v2](LICENSE). Individual files retain their SPDX terms. See [third-party notices](licenses/README.md). Independent community project, unaffiliated with Lofree.
