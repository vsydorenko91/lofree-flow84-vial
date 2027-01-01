# Install Flow84 QMK + Vial

[Open the web installer](https://vsydorenko91.github.io/lofree-flow84-vial/) in desktop Chrome. The installer uses WebHID to communicate directly with your keyboard over USB.

> This beta targets the original Flow84 OE915. Save your profile before starting. The browser resets layouts. A failed flash can leave the keyboard unusable. [Read about recovery](RECOVERY.md).

## Returning to Lofree firmware

Select **Restore stock · OE915 v2.52** only if you know this was the original version. This is experimental. Selecting the Vial keyboard requests pairing deletion before upload. Read the [stock restore steps](RECOVERY.md#factory-firmware) before connecting.

## Installing Vial

1. Open the website in Chrome. Check that the page says **Flow84 Vial** and **Beta 4**. Confirm that you have the correct keyboard and saved your layout.
2. Connect one board directly with a data cable. Set the switch to ON or OFF. Close Vial, VIA and any other updater.
3. Click **Choose keyboard**. Select the compatible keyboard. The installer checks the image before requesting update mode. The device may disconnect and the keyboard will stop typing.
4. Click **Choose bootloader**. Select the USB device that just appeared. If the board was already in loader mode, select it in step 3 and skip this step.
5. Check that the device is your board. **Install firmware** starts erasing and writing the application. Do not disconnect the keyboard or close the tab. Wait for confirmation from the loader.
6. Wait for the keyboard to restart. Test a few keys, then connect to [Vial](https://vial.rocks/) over USB. Restore your saved layout if needed.

If choosing the loader fails after the keyboard restarts, the installer keeps the verified image. Check the acknowledgement again and click **Choose bootloader**. This does not send another reset request.

## If you get stuck

| What you see | What to check |
|---|---|
| The website shows 404 | Check [GitHub’s status](https://www.githubstatus.com) and try again later, or use the [Python installer](BUILD.md). |
| The button stays grey | Check the acknowledgement box. Look for a WebHID availability message. Avoid in-app previews and mobile browsers. |
| The device list is empty | Check the cable, switch and browser permissions. Disconnect other boards. The chooser only shows matching USB interfaces. |
| The keyboard vanished after selection | This is expected during the mode change. Wait for the loader, then click Choose bootloader. |
| Wrong device or interface | Stop. Confirm the model. Shared identifiers do not prove compatibility. |
| Firmware verification failed | Reload the installer. For stock restore, check that the original file matches OE915 v2.52. |
| Transfer stopped or the keyboard no longer types | Follow [recovery](RECOVERY.md). A timeout alone does not tell you what firmware is running. |
| Vial cannot find the keyboard | Reconnect using USB, close the installer after success and check for Flow84 Vial. Bluetooth does not carry configuration commands. |

For a bug report, include the OS, browser version, switch position and last message under **File and log** Remove personal details. Never attach a layout, pairing code or device dump.
