# Before flashing

[Installer troubleshooting](INSTALLER.md) · [How the loader works](BOOTLOADER.md) · [What an update erases](UPDATE.md)

Use the original Flow84 OE915 with a working data cable and stable power. Keep a second input device available. Do not select another keyboard or a receiver, even if a USB ID looks familiar. The loader is shared across hardware and its USB identity cannot establish the exact board revision.

**Save your layout before starting.** The loader erases the application and Vial profile area. The web installer does not migrate layouts. The Python tool can transfer compatible Vial profiles. Pairings are kept separately when this firmware prepares an update. Re-pairing may still be necessary.

The firmware starts at 0x2020 and the update payload at 0x2000. It uses the existing 8 KiB loader. It also uses a settings sector for Bluetooth state that can overwrite original settings. Reinstalling an application cannot recover erased factory settings.

## If an update stops

1. While programming is in progress, leave the cable connected. Wait for the installer to report success or an error. Reaching 100% alone does not confirm success.
2. After an error, close other HID tools. If the **3554:F800** loader is still visible, open the [web installer](https://lofree-flow84-vial.perkycow8192.chatgpt.site) or the [downloaded installer](https://github.com/vsydorenko91/lofree-flow84-vial/releases/download/v0.1.0-beta.1/flow84-installer.html) in Chrome, select the loader and retry the same verified release.
3. If Flow84 Vial still runs, use ON or OFF with the cable connected and try another update. On a fresh start with USB attached, holding only Esc requests the loader. This shortcut depends on the application starting.
4. If neither appears, try a known data cable and another direct port. Stop if the device cannot be identified. No independent hardware recovery procedure has been verified here.

## Factory firmware

Returning to the original firmware after this build has **not been verified on hardware**. No vendor firmware is distributed here. The optional developer command `python flash.py stock` accepts only a user-provided `local/CompxUpgradeBinFile.bin` matching the known v2.52 digest in [container.py](../container.py). It requests deletion of saved Bluetooth state when entering the loader from this firmware. Do not use it to change hardware revisions or expect an exact factory reset.

When filing an issue include the original firmware version, keyboard revision, host OS, switch position and last installer message. Leave out pairing codes, macros, profile files and flash dumps.
