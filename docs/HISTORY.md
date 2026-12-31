# From a VIA patch to a standalone Flow84

The turning point was finding out what the factory loader needed from the application. It had its own USB implementation and knew how to write an update. If I could build a compatible image, start at the expected address and still get back into update mode, I could change everything above it.

## 1. Start with a known working application

The first reference was the OE915 v2.52 update bundled with the Lofree desktop updater. I extracted the application package and kept an unchanged copy for comparisons. The [original VIA project](https://github.com/vsydorenko91/lofree-flow-via) added remapping to that firmware. Lofree's code still ran the keyboard, including the radio.

This gave me a working reference for USB behavior. In the hybrid project I went from the patched image back to stock and then installed the patch again. I checked that the keyboard appeared over USB and typed after each transfer. That round trip covered the **hybrid**. The standalone version later changed how Bluetooth settings are stored, so I tested it separately. A return from Beta 2 to stock and back worked once on my keyboard, checked over USB only.

## 2. Separate the update file from the contents of the chip

The first 8 KiB of the vendor file looked like a natural place for the bootloader. They turned out to be a header containing identifiers, lengths and USB command templates. The updater used them to prepare reports. The first application data went to address 0x2000.

To study power-on behavior, I installed a temporary diagnostic application on my keyboard. It returned the resident loader over USB. Two independent 8 KiB reads matched byte for byte. This required a running diagnostic application and a prior flash. At the time I accepted the risk of losing the board without a proven external recovery route.

The [original account of the capture](https://github.com/vsydorenko91/lofree-flow-via/issues/1#issuecomment-8130132571) and the [historical tests](https://github.com/vsydorenko91/lofree-flow-via/blob/b28d8c6034653fafa20bd9e42416500a5a34fad1/tests/test_bootloader_bounds.py) document the distinction. The private sample stayed outside the release. Neither the builder nor the installer needs it.

## 3. Learn which decisions belong to the loader

I executed the captured reset path in Unicorn, replacing peripheral reads and writes with a model. Changing the settings record selected either the update path or the application entry. Separately, I recorded which sectors the erase routine requested. Two design decisions followed.

- Link the new application at the address the loader already uses. Generate the update header from fields in Python.
- Keep a way back into the loader inside the application. A key held at power-on helps only if startup gets far enough to scan it.

[Boot sequence](BOOTLOADER.md) and [flash map](UPDATE.md) explain those choices.

## 4. Make the first experiments temporary

Early model runs stopped the processor at different points in startup, then simulated a cold reset with the settings retained. A return request written early could survive a later crash. A crash before it was written was still a risk.

The hardware trial build requests the loader before it initializes the keyboard and radio. At the end of a session it restarts. The host can then install the regular image and restore a saved profile. I checked USB enumeration, input, settings and updates separately before relying on the wireless path. A timer does not rescue a stopped CPU. The normal release deliberately boots as a keyboard on the next power cycle.

## 5. Replace the parts the patch used to inherit

The standalone port had to scan the matrix, drive the lights, implement USB reports, run the Vial QMK core and save profiles. This is why a remap can work on battery after Vial closes. The same key processing feeds both transports.

My first Bluetooth fixture ran host logic on the keyboard while a computer simulated the controller over USB. It tested pairing and reports without proving that the radio could transmit. The final firmware uses a small radio driver and link layer on the BK3635 itself. The [radio notes](RADIO.md) cover timing, calibration and the problems found while pairing with a Mac.

## 6. Keep pairings across an update

The first wireless trials exposed a second problem. Even a small upload erased the area holding the Bluetooth journal. The profile could be restored from a computer, but a layout file should never contain pairing keys.

I added a separate save path for Bluetooth state on the keyboard. Later trials showed that the keyboard could reconnect after updates without entering another code. This uses a sector previously used by the factory application. Pairings can still be lost after a failed save or an unexpected reset. [Storage details](UPDATE.md#what-survives-an-update).

The public build now reproduces the working application without the vendor updater. [How to check it](TESTING.md).
