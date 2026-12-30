# Build, test and update

Use Git and Python 3.13. Run commands from the repository root. The firmware builds without a stock updater, keyboard, bootloader dump or local settings.

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r tests/requirements.txt
python build.py --fetch
python build.py --trial
python -m unittest discover -s tests -v
node tests/web.mjs
```

On Windows use `.venv\Scripts\activate`. The first build fetches pinned upstream sources under `local/`. Run `python build.py` for subsequent builds. The release image is **out/flow84.bin**. The trial image is a separate development build with a return timer. Never distribute it as a regular update.

The release source bundle includes the pinned source trees. Extract it and run the same steps without `--fetch`. The builder checks the revision of each Git checkout, or the bundled revision marker in a source distribution. Verify the archive checksum before extracting.

## Settings and manual installation

Read [recovery notes](RECOVERY.md). Connect a single supported keyboard over USB and close Vial. On an existing Flow84 Vial installation, save a separate copy first.

```sh
python flash.py backup my-layout.vil
python flash.py install
python flash.py report
```

For the first install from a compatible original board, skip the backup command. The tool cannot read factory layouts. The install command writes the local release build. It reads a compatible Vial profile twice before updating, saves it under `local/profiles/`, restores it and checks the result. If requested, hold Esc and Enter to allow macro changes. To restore a file separately, run `python flash.py restore my-layout.vil`. Treat layout files as private because macros may contain personal text. They do not contain Bluetooth keys.

`report` prints recent radio activity, voltage and time spent asleep. Sleep percentages are not battery life estimates. `watch` is an experimental macOS diagnostic.

## Offline installer

To build the standalone installer, run `python tools/offline.py` after building the release image. Open `out/flow84-installer.html` in desktop Chrome or run `node tests/browser.cjs "file://$PWD/out/flow84-installer.html"` to test with simulated USB.

## Project map

- [src](../src/) contains matrix scanning, QMK integration, USB, power, storage and the BLE stack. [vial.json](../src/vial.json) is embedded at build time.
- [build.py](../build.py) compiles and links the image. [container.py](../container.py) creates the OE915 header, validates checksums and generates USB reports.
- [tests](../tests/) models the handoff to the application at 0x2020, peripheral registers, USB and a Bluetooth central. This does not execute the factory loader by default.
- [web](../web/) is a static WebHID installer. With Node 22+, run `node tests/web.mjs` to validate the release packet stream. For a local preview copy `out/flow84.bin` into `web/`, run `python -m http.server 8098 --bind 127.0.0.1 -d web` and open http://127.0.0.1:8098/. With Playwright and desktop Chrome installed, run `node tests/browser.cjs` in another terminal. It replaces WebHID with simulated devices.
- [tools/draw.py](../tools/draw.py) generates the keyboard illustration from the layout.
