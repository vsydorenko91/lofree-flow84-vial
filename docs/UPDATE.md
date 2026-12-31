# Anatomy of a Flow84 update

The first beta contains **63,374 bytes of application code and initialized data**. That is 61.9 KiB, including the keyboard core and Bluetooth. There are three useful measurements depending on what you are comparing.

## The file, the payload and the program

| Part of flow84.bin | Bytes | Purpose |
|---|---:|---|
| Container header | 8,192 | Host metadata and USB command templates. The host consumes this locally. |
| Application prefix | 32 | First payload block at 0x2000 |
| Linked .text | 63,352 | Instructions, read-only data, vectors and embedded Vial layout |
| Initial .data | 22 | Values copied to RAM during startup |
| Padding | 18 | Completes the final 32-byte transfer |
| **Complete file** | **71,616** | **69.9 KiB** |

The USB payload is **63,424 bytes**. The first 8 KiB in the file happen to be the same size as the loader on the chip. They contain different things. Replacing the header with a loader dump would produce an invalid update.

The first unused address after the payload is 0x117C0. That leaves 59,456 bytes before the profile area. The build reports 10,656 bytes up to the end of static RAM allocations and 22,112 bytes between that point and the stack top. The latter is a layout allowance, not a measurement of peak stack use.

## Main flash on this board

All addresses here are byte offsets. The end of each range is exclusive.

| Start | End | Use |
|---|---|---|
| 0x00000 | 0x02000 | Resident factory loader, outside the application upload |
| 0x02000 | 0x02020 | Application prefix |
| 0x02020 | 0x20000 | Application budget enforced by the build |
| 0x20000 | 0x22000 | Vial profile copy A |
| 0x22000 | 0x24000 | Vial profile copy B |
| 0x24000 | 0x27E00 | Bluetooth and battery journal, 31 sectors |
| 0x27E00 | 0x28000 | Reserved final sector, excluded from this project’s writes |

The chip has two more sectors in a separate settings address space. Settings sector A holds the update request and settings sector B can hold a Bluetooth backup. Both are separate from the two Vial profile copies in the table.

The [historical loader model](https://github.com/vsydorenko91/lofree-flow-via/blob/b28d8c6034653fafa20bd9e42416500a5a34fad1/tests/test_bootloader_bounds.py) recorded 303 erase requests of 512 bytes, covering 0x2000 through 0x27DFF. That explains why even a 61.9 KiB program can erase a profile far beyond the last byte it writes. The application limit is deliberately lower than the loader's upload ceiling.

## How the builder creates the image

1. [build.py](../build.py) compiles for ARM7TDMI, links the vectors at 0x2020, and takes the linked code and initial data from the ELF file. Uninitialized RAM occupies no bytes in the file.
2. [container.py](../container.py) constructs a fresh header using the OE915 format. It includes the container and chip identifiers, USB identities and command templates. It places the fixed application prefix in front of the linked bytes and pads the payload.
3. The packager records the payload length, complemented CRC32 and header checksum. Header lengths use little endian. Fields in the USB command templates use big endian.
4. The builder checks that the program fits before the profile area and runs the same container validation used for installation. The public release also has a SHA-256 digest. Check your download against the release assets before flashing.

## USB transfer

The host asks a running application to enter update mode, then waits for a new USB device. If the loader is already running, the first step is unnecessary.

| Phase | Expected behavior | Reason to stop |
|---|---|---|
| Validate | Installer recognizes the device interface and verifies the image | Wrong interface, unknown board or file mismatch |
| Prepare | Loader acknowledges erase readiness in state 1 or 2 with detail 1 | Unexpected state or timeout |
| Transfer | Each data report carries 32 bytes. The loader echoes data back. | Repeated mismatches, timeout or premature completion |
| Check | State 5 may arrive while the loader checks the image | Verification before the last packet |
| Complete | State 136 confirms completion | 100% in the progress bar alone is insufficient |
| Restart | USB returns as Flow84 Vial. Test keys and open Vial. | Missing application or continued loader mode |

Beta 2 uses one prepare report and 1,982 data reports. The Python representation includes the report ID in each 49-byte record. WebHID takes the ID separately and sends 48 bytes of data. [Protocol tests](../tests/web.mjs) compare a digest of the complete outgoing stream against the Python reference.

## What survives an update

- **Layout and macros.** During normal use, the application waits for a quiet period and alternates between two 8 KiB profile copies. It checks the sequence and CRC, then uses a final commit word to distinguish complete writes. Both slots are erased during a firmware update. Save a layout on the computer before flashing.
- **Bluetooth.** During normal use the board rotates records through a journal. Before a planned update, the Vial application tries to copy its Bluetooth state to chip settings sector B. On startup it checks the saved copy and journal records. Jumping straight into a loader or losing power can prevent a fresh backup.
- **Original factory settings.** The vendor application used sector B too. This project can overwrite its contents. An original firmware image cannot reproduce unique settings that have already been replaced.
- **Bootloader.** The upload starts at 0x2000. The loader remains on the board. It provides no automatic second copy of the previous application.

See [the storage implementation](../src/storage.c), [recovery notes](RECOVERY.md) and [verification steps](TESTING.md).
