# v0.1.0-beta.4

**The Flow84 now works with a Logi Bolt receiver.** The receiver keeps its own firmware and can be shared with a Logitech mouse.

## Logi Bolt

- Tap Fn + 4 to type through the receiver. Keys, media keys and the battery level work.
- To pair, connect the keyboard and the receiver to one computer, run `python tools/bolt.py pair` from the [source](https://github.com/vsydorenko91/lofree-flow84-vial) and type the code. [Full instructions](https://github.com/vsydorenko91/lofree-flow84-vial/blob/main/docs/BOLT.md).
- I tested one receiver on one Mac, next to an MX Master 3S. Mouse keys don’t work this way, and Options+ can’t change settings of the keyboard.

## Custom 2.4 GHz receiver, as an example

Fn + 5 opens an experimental encrypted link to a receiver of your own. I tried it with a reprogrammed 8BitDo Ultimate 2.4G receiver. Its firmware isn’t included, so for now this is for developers.

## Switch, lights and sleep

- **The switch.** ON is the cable alone now. Without a cable the keyboard stays off, and a key answers with two red flashes. BT is wireless, also with the cable connected.
- Wireless, the key lights turn off after 10 idle minutes instead of 10 seconds, and a connected keyboard sleeps after 2 hours instead of 30 minutes. A searching one sleeps after 2 minutes. These follow Keychron’s QMK firmware.
- The side lights stay dark without USB until you press Fn + ←.

## Connection

- When the other side moves the time of the radio events, the keyboard finds it again by itself. Before, such a move could end the connection.
- `python tools/bolt.py watch` shows the radio counters while you type through Bolt.

## Updating

- The Python installer puts Bolt on Fn + 4 if that place is free in your layout.
- If you load a layout saved with an earlier beta, assign Bolt yourself. It is in the User tab of Vial.

Thanks to [Solaar](https://github.com/pwr-Solaar/Solaar), [EC34](https://github.com/chandler5314/ec34-4in1) and [logi-bolt-receiver](https://github.com/kolezka/logi-bolt-receiver), whose published work made the Bolt support possible.

[Web installer](https://vsydorenko91.github.io/lofree-flow84-vial/) · [Recovery](https://github.com/vsydorenko91/lofree-flow84-vial/blob/main/docs/RECOVERY.md)

Save your layout before installing. The browser installer resets it.

# v0.1.0-beta.3

**Update if you use Beta 1 or 2.** Both could hang for about 1.5 seconds during Bluetooth use. The keyboard then blinked quickly and dropped keys until it reconnected.

- Fixed the hang. The processor could stop at the exact moment of a radio event and never wake up.
- Fn + B shows the battery level on the side light for two seconds.
- Fn + C changes the front lamp: while charging, also when full, or off. It now goes out when the battery is full. The old behavior is one press away.
- Lights turn off after 10 seconds on battery instead of 30, which lets deep sleep start sooner.
- A connected keyboard sleeps after 30 idle minutes instead of 10.
- At 10% battery or less a red side light appears after each key press.
- `flash.py report` shows a black box with the last steps before an unexpected restart.

Show charge and Front lamp are also in the User tab of Vial. If you load a layout saved with an earlier beta, assign them yourself.

[Web installer](https://vsydorenko91.github.io/lofree-flow84-vial/) · [Recovery](https://github.com/vsydorenko91/lofree-flow84-vial/blob/main/docs/RECOVERY.md)

Save your layout before installing. The browser installer resets it.

# v0.1.0-beta.2

- Retry bootloader selection after a USB error without restarting the keyboard again.
- Restore the original OE915 v2.52 firmware with file verification and retry support.

[Web installer](https://vsydorenko91.github.io/lofree-flow84-vial/) · [Recovery](https://github.com/vsydorenko91/lofree-flow84-vial/blob/main/docs/RECOVERY.md)

Save your layout before installing. Stock restore is experimental and only for keyboards originally running v2.52. It clears Bluetooth pairings before upload.

# v0.1.0-beta.1

First public beta of QMK + Vial for the original Lofree Flow84 (OE915).

- USB and Bluetooth LE with three device slots
- Eight layers, 32 macros and automatic layout saving
- Mac and Windows layouts, backlighting and sleep

[Web installer](https://vsydorenko91.github.io/lofree-flow84-vial/) · [Recovery](https://github.com/vsydorenko91/lofree-flow84-vial/blob/main/docs/RECOVERY.md)
