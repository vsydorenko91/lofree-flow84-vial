<h1 align="center">Lofree Flow84 · QMK + Vial</h1>
<p align="center">QMK firmware for the original 84-key Flow. Remap in Vial, then type over USB or Bluetooth.</p>
<p align="center"><img src="web/flow84.svg" width="650" alt="Flow84 layout with Fn and the three Bluetooth slot keys highlighted"></p>
<p align="center"><b><a href="https://lofree-flow84-vial.perkycow8192.chatgpt.site">Install in your browser</a></b> · <a href="https://github.com/vsydorenko91/lofree-flow84-vial/releases/download/v0.1.0-beta.1/flow84-installer.html">Offline installer</a> · <a href="https://github.com/vsydorenko91/lofree-flow84-vial/releases/tag/v0.1.0-beta.1">Beta 1 downloads</a> · <a href="https://vial.rocks/">Open Vial</a> · <a href="docs/RU.md">По-русски</a></p>

Set up your keyboard once in [Vial](https://vial.rocks/) over USB. Your changes save automatically on the keyboard, so you can close Vial, unplug the cable and keep using the same shortcuts over Bluetooth.

**Only 61.9 KiB** for the complete application, including QMK, Vial, USB and Bluetooth LE. The [downloadable image](docs/UPDATE.md) is 69.9 KiB with its update header.

[How we reused the factory bootloader](docs/BOOTLOADER.md) · [Project history](docs/HISTORY.md) · [All documentation](docs/README.md)

## Built for the BK3635

We didn’t have access to a compatible SDK for the BK3635 chip, so we wrote the Flow84 hardware support from scratch. That meant getting the key matrix, USB, lights, flash storage, sleep and wake working on the board. We kept the factory bootloader so you can still install updates over USB.

**The Bluetooth LE stack is our own.** It runs on the keyboard and handles the radio, connection timing, passkey pairing, reconnection, battery reporting and wireless key presses. [How we got Bluetooth working](docs/RADIO.md).

[Vial QMK](https://github.com/vial-kb/vial-qmk) handles key processing and remapping. We use [micro-ecc and tiny-AES-c](licenses/README.md) for cryptographic operations. The build needs neither a vendor SDK nor a copy of the factory firmware.

## What works

- **Automatic Mac and Windows layouts.** Plug into a Mac and the keyboard switches to the Mac layout. Plug into a Windows PC and it switches back. Bluetooth uses the last layout detected over USB. You can also switch manually with **Fn + N** for Windows or **Fn + M** for Mac.
- **All 84 keys and 8 layers.** Remap any key. Layers 0–3 cover Windows, Mac and their Fn shortcuts. Layers 4–7 are yours.
- **Mod-Tap and Layer-Tap.** You can make Caps Lock send Esc when tapped and act as Ctrl when held. Or hold Space to get a layer of navigation keys.
- **32 macros.** Put a snippet of text or a sequence of shortcuts on one key. Macros share 2 KiB of storage.
- **Tap Dance and combos.** Give a key different actions for a single or double tap, or press two keys together for a shortcut.
- **Three Bluetooth devices.** Pair once, then switch with **Fn + 1**, **Fn + 2** or **Fn + 3**. The keyboard reports its battery level over Bluetooth.
- **Lighting.** Adjust the white backlight, turn on breathing or change the color, speed and effects of the RGB side lights.
- **Sleep and wake.** On battery, the lights go out after 30 seconds. The keyboard sleeps after 3 minutes without a connection or 10 minutes of inactivity while connected. Tap a key to wake it. That first tap won’t type anything.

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

Open the [web installer](https://lofree-flow84-vial.perkycow8192.chatgpt.site) in desktop Chrome. For offline use, [download flow84-installer.html](https://github.com/vsydorenko91/lofree-flow84-vial/releases/download/v0.1.0-beta.1/flow84-installer.html). It includes the firmware and runs locally in desktop Chrome. No server, extensions or separate firmware file required.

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

## What's been tested

Pairing, typing and reconnecting after updates were tested on one Flow84 with a Mac. Short sleep tests ran with the cable attached. Key wake from deep sleep and the browser installer were tested in simulation. Windows Bluetooth, battery life and factory rollback still need hardware testing.

Vial configuration requires USB. There’s no separate 2.4 GHz receiver mode.

[Build and test](docs/BUILD.md) · [Recovery](docs/RECOVERY.md) · [Bluetooth LE](docs/RADIO.md) · [Report an issue](https://github.com/vsydorenko91/lofree-flow84-vial/issues)

Firmware distributed under [GPL v2](LICENSE). Individual files retain their SPDX terms. See [third-party notices](licenses/README.md). Independent community project, unaffiliated with Lofree.
