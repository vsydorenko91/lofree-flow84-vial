# v0.1.0-beta.1

First public beta for the **original Flow84 OE915**. The application takes just 61.9 KiB, including USB and Bluetooth LE.

**[Install in Chrome](https://lofree-flow84-vial.perkycow8192.chatgpt.site)** · For offline use, [download flow84-installer.html](https://github.com/vsydorenko91/lofree-flow84-vial/releases/download/v0.1.0-beta.1/flow84-installer.html) and open the saved file in desktop Chrome. The firmware is embedded. The separate .sha256 file verifies this HTML download. [Generator](https://github.com/vsydorenko91/lofree-flow84-vial/blob/main/tools/offline.py)

- Remap all 84 keys over USB in Vial. Eight layers, 32 macros and onboard autosave.
- Type over USB or Bluetooth LE. Switch between three computers with Fn + 1, 2 or 3.
- Use Mac and Windows layers, adjust white backlighting and side RGB, and let the keyboard sleep when idle.

[Instructions](https://github.com/vsydorenko91/lofree-flow84-vial#readme) · [Recovery](https://github.com/vsydorenko91/lofree-flow84-vial/blob/main/docs/RECOVERY.md)

**Save your layout first.** The browser install resets it. Factory settings and pairings may be lost. There is a risk of an unusable keyboard. Do not use on Flow Lite, Flow 2, Flow100 or unverified revisions. Bluetooth was tested on macOS. Windows Bluetooth, factory rollback and battery endurance remain unverified. WebHID tests used simulated devices.

The installer uses the same `flow84.bin` as this release. `SHA256SUMS` covers the firmware and the full source bundle with pinned dependencies.
