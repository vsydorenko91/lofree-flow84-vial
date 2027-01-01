# What I checked

It helps to separate three questions. Can the host deliver the right bytes? Can the application start and run? Can a particular physical keyboard be recovered if something goes wrong? Each requires different evidence.

| Evidence | What it covers | What it cannot prove |
|---|---|---|
| Two matching reads of the original loader | Identity of one device sample | That all revisions share it |
| Historical Unicorn tests using the private sample | Reset decisions, application boundaries and erase requests | Physical flash behavior under every power failure |
| Public Unicorn tests with a modeled handoff | Application startup, key processing, USB, profile saves, loader requests and BLE behavior | The vendor loader's internal decisions or actual RF performance |
| Browser tests in Chrome | Installer controls, filters, image validation and simulated USB exchanges | Browser permissions and a real end-to-end flash on every host |
| Development keyboard and Mac | Pairing, typing, reconnecting after updates, connected sleep with key wake, 20,000 processor halts aimed at the timing that used to hang, keys, media keys and battery through one Logi Bolt receiver, and one Beta 2 round trip to stock and back over USB | Windows Bluetooth, battery endurance, independent recovery, or typing and Bluetooth on the restored stock firmware |

## Reproduce the public checks

Follow the [build guide](BUILD.md) first. Both the normal build and the trial build are required for the suite. Run these commands from the repository root with the virtual environment active.

~~~sh
python -m unittest discover -s tests -v
node tests/web.mjs
npm install
cp out/flow84.bin web/
python -m http.server 8098 --bind 127.0.0.1 -d web
~~~

In another terminal, with the local server running, run the browser checks from the repository root.

~~~sh
node tests/browser.cjs
~~~

The last command uses the local desktop Chrome installation and simulated HID devices. It exercises stock, Vial, direct loader, wrong device, corrupted firmware and unavailable WebHID. It also checks refusal of a bad stock file and a failed download. With the verified [factory image](RECOVERY.md#factory-firmware) in `local/CompxUpgradeBinFile.bin`, it additionally checks a Vial restore, loader retry and incorrect source device. Set `TEST_REMOTE_STOCK=1` to exercise the online download. A successful simulated restore must send exactly 4,381 reports matching the Python stream. The test stops short of physical USB access. The browser and Python installers share the wire format described in [Anatomy of an update](UPDATE.md).

## Check the exact release without a device

~~~sh
python - <<'PY'
from pathlib import Path
import hashlib, json
from container import upgrade_reports
data = Path('out/flow84.bin').read_bytes()
meta = json.loads(Path('out/flow84.json').read_text())
digest = hashlib.sha256(data).hexdigest()
assert digest == meta['sha256']
reports = list(upgrade_reports(data))
print('application bytes', meta['code'])
print('file bytes', len(data))
print('USB reports', len(reports))
print('file SHA-256', digest)
print('USB stream SHA-256', hashlib.sha256(b''.join(reports)).hexdigest())
PY
~~~

For v0.1.0-beta.4 expect 73,202 application bytes, 81,440 file bytes and 2,290 reports. The file digest is `3c48ede6f839ed3d05ac4ea769d11d924bb3172e8baaceae51f641ca959aeef5`. Compare it with the [published release](https://github.com/vsydorenko91/lofree-flow84-vial/releases/tag/v0.1.0-beta.4). Rebuilding modified sources will normally produce different results.

## Where to look in the tests

- [Board model](../tests/chip.py) sets up memory, peripheral hooks and the application handoff. The default tests start at 0x2020 without loading proprietary code.
- [USB tests](../tests/test_usb.py) cover the update request, Esc startup, trial marker, profile persistence, interrupted saves, Vial editing and typing.
- [Bluetooth tests](../tests/test_bluetooth.py) use a [simulated central](../tests/computer.py) for pairing, reconnects, changes of slot, sleep, wake and update persistence.
- [Bolt tests](../tests/test_bolt.py) pair through the same simulated central, check the reports, HID++ and the long window. [Tool tests](../tests/test_tool.py) cover tools/bolt.py. Neither models a real receiver.
- [Receiver tests](../tests/test_receiver.py) cover the experimental receiver.
- [Web protocol](../tests/web.mjs) checks the byte stream and rejects bad echoes, premature success and a corrupted image.
- [Browser tests](../tests/browser.cjs) run the UI against fake devices. They also check that the installer doesn't start erasing when a device is merely selected.

The older [VIA loader tests](https://github.com/vsydorenko91/lofree-flow-via/blob/b28d8c6034653fafa20bd9e42416500a5a34fad1/tests/test_bootloader_bounds.py) are separate. They require a local 8 KiB sample with SHA-256 `d386f6ffc99ee62cf1c304e3a452871beaed8ed553afe9dd5c5ca25bc8d2038e`. They skip when it is absent. There is no need to obtain one to build, install or test this release.

## After a real installation

Record the release, original board revision, operating system and result of each check. Confirm the keyboard reappears in USB mode, sends keys, opens in Vial and retains a harmless layout change after a normal restart. Pair one Bluetooth slot, reconnect, then check wake on battery. Keep separate notes for the transfer, boot, settings and wireless behavior. Do not interrupt an upload to test recovery on your only keyboard.
