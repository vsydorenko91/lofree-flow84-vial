# QMK + Vial for the Lofree Flow84, with Logi Bolt support

[По-русски](docs/RU.md) · [Documentation](docs/README.md) · [Beta 4](https://github.com/vsydorenko91/lofree-flow84-vial/releases/tag/v0.1.0-beta.4)

<img src="web/flow84.svg" width="420" alt="Lofree Flow84 with the Bluetooth shortcuts highlighted">

## <img src="docs/bolt-receiver.svg" height="24" alt=""> New in Beta 4: Logi Bolt

**The Flow84 now types through an unmodified Logi Bolt receiver.** It shares the receiver with your Logitech mouse, and no Bluetooth is needed on the computer. Keys, media keys and the battery level work. Pair it once in Chrome with Logitech’s own [Logi Web Connect](https://logiwebconnect.com) or in OpenLogi, then tap **Fn + 4**. [Setup, limits and how it works](docs/BOLT.md).

**Custom 2.4 GHz receivers, as an example.** Fn + 5 opens an experimental encrypted link to a receiver of your own. I tried it with an 8BitDo Ultimate 2.4G receiver running my own firmware. That firmware isn’t included, so this is a starting point for developers: the keyboard side is in [receiver.c](src/receiver.c). [Details](docs/BOLT.md#a-custom-24-ghz-receiver).

[All changes](CHANGELOG.md)

## What works

- All 84 keys are remappable. Windows, Mac and their Fn layers use four of the eight layers.
- USB detects whether to use the Mac or Windows layout. Bluetooth keeps the last USB selection.
- Bluetooth supports three paired devices and reports the battery level. A Logi Bolt receiver works as a fourth connection, with the battery level in tools such as OpenLogi or Solaar. [How it works](docs/BOLT.md).
- Vial supports Mod-Tap, Layer-Tap, Tap Dance, combos and 32 macros sharing 2 KiB. For example, you can set Caps Lock to send Esc on a tap and Ctrl on a hold.
- Wireless, the key lights turn off after 10 idle minutes and the keyboard sleeps after 2 hours, as in Keychron’s QMK firmware. Without a connection it sleeps after 2 minutes. **Light time** in Vial shortens the lights. The side lights stay dark without USB until you press Fn + ←. The first key press wakes it from that sleep without typing.
- Fn + B shows the battery level on the side light. The front lamp breathes while charging. Fn + C also keeps it on when full, or turns it off.

<details>
<summary>Other supported features</summary>

- 32 slots each for Tap Dance, combos, key overrides and alternate repeats.
- Adjustable tap and hold timing, Chordal Hold, one-shot keys, Caps Word, Repeat, Auto Shift, Layer Lock, Tri Layer, Space Cadet and Grave Escape.
- Mouse keys, media and system controls, Caps Lock and charging indicators.
- USB NKRO and boot protocol. Bluetooth supports six simultaneous keys plus modifiers.
- Adjustable brightness, breathing, color, speed and lighting effects.
- A red side light after each key press at 10% battery or less, then low battery shutdown. Connect the cable or move the switch to wake the keyboard after shutdown.

</details>

## Before installing

This is an unofficial beta. I tested pairing, typing, reconnection after updates and key wake from deep sleep on one Flow84 with a Mac. I ran the installer pages against the real keyboard through a local USB bridge, without Chrome’s own device picker. Typing through a Logi Bolt receiver works on the same Mac. I haven’t verified Windows Bluetooth or battery life.

**The browser installer resets your layout and may erase Bluetooth pairings.** A failed update can leave the keyboard unusable. Read the [recovery notes](docs/RECOVERY.md) first.

## Installation

1. If you already use Vial, back up your layout with **File → Save current layout**. You may need to recreate factory or VIA settings by hand.
2. Close keyboard utilities. Connect one Flow84 with a USB data cable and set the switch to **ON** or **OFF**.
3. Open the [web installer](https://vsydorenko91.github.io/lofree-flow84-vial/) in desktop Chrome. Select **Choose keyboard**, then **Choose bootloader** after the keyboard restarts.
4. Click **Install firmware**. Keep the tab open and the cable connected until the installer confirms the upload.
5. When **Flow84 Vial** appears, open [Vial](https://vial.rocks/) over USB and load your layout. If prompted to unlock the keyboard, hold **Esc + Enter** for five seconds.

For updates from an earlier build of this project, the [Python installer](docs/BUILD.md) can transfer your Vial profile automatically.

## Return to stock firmware

**Experimental, only for a Flow84 that originally ran OE915 v2.52.** I made the round trip once on my keyboard with Beta 2, up to USB detection. I didn’t test factory typing or Bluetooth afterwards. If you don’t know the original version, stop here.

Save your layout first. In the [USB installer](https://vsydorenko91.github.io/lofree-flow84-vial/#install), select **Restore stock · OE915 v2.52**. Choosing the Vial keyboard requests deletion of Bluetooth pairings **before** the upload. Select the bootloader, then confirm **Restore stock v2.52**. Old settings won’t come back.

The installer fetches the Lofree image from my VIA project and checks its SHA-256. See [recovery and retry instructions](docs/RECOVERY.md#factory-firmware).

## Bluetooth and shortcuts

| Switch | USB connected to an active computer | On battery |
|---|---|---|
| BT | Bluetooth while charging | Bluetooth |
| ON | USB | Off. Two red flashes of the side light after a key say so |
| OFF | USB, including updates | Off until the switch moves or a cable is connected |

**Pair a computer.** With the switch at BT, tap **Fn + 1**, **2** or **3** to select a slot. Holding the combination for two seconds forgets that slot's previous computer. Open the computer's Bluetooth settings and choose **Flow84 Vial**. Type the displayed code on the number row and press **Enter** within 25 seconds. **Esc** cancels. On macOS, pair in System Settings for automatic reconnection.

Slow blinking means the slot is available. Fast blinking means the keyboard is looking for a saved computer. The light stays on while waiting for the code. After 30 seconds the search switches to brief flashes.

**Pair a Logi Bolt receiver.** Open [Logi Web Connect](https://logiwebconnect.com) in Chrome, or OpenLogi, and add a device. With the switch at BT, hold **Fn + 4** for two seconds. Type the code on the number row and press **Enter**. From then on a tap of **Fn + 4** selects the receiver. [Details and limits](docs/BOLT.md).

| Shortcut | Action |
|---|---|
| Fn + 1 / 2 / 3 | Bluetooth computer. Hold two seconds to pair a new one |
| Fn + 4 | Logi Bolt receiver. Hold two seconds to forget it |
| Fn + 5 | Custom 2.4 GHz receiver, experimental. Does nothing without one |
| Fn + N / M | Windows / Mac layout |
| Fn + W A S D | Arrow keys |
| Fn + F5 / F6 | Dim / brighten the keys |
| Fn + B | Battery on the side light for two seconds: green, yellow at 50% or less, red at 20% or less |
| Fn + C | Front lamp: while charging, also when full, off |
| Fn + ← / → | Next side light effect / next hue. Wireless, the first press turns the side lights on, and the cycle ends with off |
| F7–F12 on Mac | Playback and volume. Hold Fn for function keys |

If you load a layout saved with an earlier beta, assign **Show charge**, **Front lamp** and **Bolt** from the User tab yourself. The Python installer adds Bolt at Fn + 4 if that place is free.

To turn automatic layout switching back on, assign **Auto layer** to a key in Vial and press it.

## Development

[Vial QMK](https://github.com/vial-kb/vial-qmk) handles key processing and remapping. I didn’t have a compatible BK3635 SDK, so I wrote the board drivers and [Bluetooth LE stack](docs/RADIO.md) from scratch. I kept the [factory USB bootloader](docs/BOOTLOADER.md). The application takes 71.5 KiB, or 79.5 KiB with the update header.

## Thanks

The Logi Bolt support builds on what others found out and published:

- [Solaar](https://github.com/pwr-Solaar/Solaar): the HID++ messages for pairing and for the slots of the receiver.
- [EC34](https://github.com/chandler5314/ec34-4in1) by chandler5314: a keyboard that already worked with Bolt. Its notes were my starting point.
- [logi-bolt-receiver](https://github.com/kolezka/logi-bolt-receiver) by kolezka: the report sizes of the MX Keys Mini.

Lights and sleep times follow [Keychron’s QMK firmware](https://github.com/Keychron/qmk_firmware).

## More

[Build instructions](docs/BUILD.md) · [Tests](docs/TESTING.md) · [Project history](docs/HISTORY.md) · [Issues](https://github.com/vsydorenko91/lofree-flow84-vial/issues)

This is an independent project, unaffiliated with Lofree, Logitech or 8BitDo. The firmware is distributed under [GPL v2](LICENSE). See individual files for SPDX terms and the [third-party notices](licenses/README.md).
