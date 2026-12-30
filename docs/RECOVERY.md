# Before flashing

[Installer troubleshooting](INSTALLER.md) · [How the loader works](BOOTLOADER.md) · [What an update erases](UPDATE.md)

Use the original Flow84 OE915 with a working data cable and stable power. Keep a second input device available. Do not select another keyboard or a receiver, even if a USB ID looks familiar. The loader is shared across hardware and its USB identity cannot establish the exact board revision.

**Save your layout before starting.** The loader erases the application and Vial profile area. The web installer does not migrate layouts. The Python tool can transfer compatible Vial profiles. Pairings are kept separately when this firmware prepares an update. Re-pairing may still be necessary.

The firmware starts at 0x2020 and the update payload at 0x2000. It uses the existing 8 KiB loader. It also uses a settings sector for Bluetooth state that can overwrite original settings. Reinstalling an application cannot recover erased factory settings.

## If an update stops

1. While programming is in progress, leave the cable connected. Wait for the installer to report success or an error. Reaching 100% alone does not confirm success.
2. After an error, close other HID tools. If the **3554:F800** loader is still visible, open the [web installer](https://vsydorenko91.github.io/lofree-flow84-vial/) or the [downloaded installer](https://github.com/vsydorenko91/lofree-flow84-vial/releases/download/v0.1.0-beta.1/flow84-installer-restore.html) in Chrome, select the loader and retry the same verified release.
3. If Flow84 Vial still runs, use ON or OFF with the cable connected and try another update. On a fresh start with USB attached, holding only Esc requests the loader. This shortcut depends on the application starting.
4. If neither appears, try a known data cable and another direct port. Stop if the device cannot be identified. No independent hardware recovery procedure has been verified here.

## Factory firmware

**Experimental.** I haven’t verified a return from QMK + Vial to stock on hardware. Only proceed on a first-generation Flow84 originally running OE915 v2.52. The USB loader cannot identify your original version. If you’re unsure, stop.

1. Save your Vial layout. Close keyboard tools, connect one board by USB and set the switch to ON or OFF.
2. Open the [installer](https://vsydorenko91.github.io/lofree-flow84-vial/#install) and select **Restore stock · OE915 v2.52**. Leave the retry box unchecked on the first attempt.
3. The installer uses the [original Lofree update](https://raw.githubusercontent.com/vsydorenko91/lofree-flow-via/364af9ff7e66f384c0010510bded9cb04df95e75/stock/CompxUpgradeBinFile.bin) from my VIA repository. You can also select a local copy. The installer checks its size (148,336 bytes), SHA-256 and update container before requesting a reboot. The Vial repository and standalone HTML do not include the vendor binary.
4. Accept the warning and choose **Flow84 Vial**. This requests deletion of saved Bluetooth state immediately, even if you stop before the final upload.
5. Choose the newly connected bootloader, check the selected version and confirm **Restore stock v2.52**. Leave the tab open and cable connected until confirmation. The upload replaces the application and Vial profile. It cannot restore erased settings.
6. Wait for the keyboard to restart. Test USB typing before pairing Bluetooth again. Loader confirmation only verifies the transfer.

If a stock restore stopped after the pairing cleanup request and the board is still in the loader, select the same stock image and enable **Retry an interrupted stock restore**. A direct loader upload skips cleanup. If you entered the loader another way, reinstall Vial first and start the restore from Vial. If neither interface appears, see the recovery limits above.

Expected SHA-256 for the stock BIN is `7c061d9ce66c0b45e7d9f02e5d467af78cd537a88529b90fccb5dbf6dbccc7de`. The developer command `python flash.py stock` expects this same file at `local/CompxUpgradeBinFile.bin` and starts the transfer without the browser confirmation steps.

When filing an issue include the original firmware version, keyboard revision, host OS, switch position and last installer message. Leave out pairing codes, macros, profile files and flash dumps.
