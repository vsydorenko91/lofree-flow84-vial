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
