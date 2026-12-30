# Keeping the factory bootloader

The original Flow84 already has an updater in the first 8 KiB of the chip. Our release leaves it in place. The code we provide consists of a replacement keyboard application, a packager and two host installers. There is no separate bootloader installation.

## What runs at power-on

~~~mermaid
flowchart TD
    A[Power-on or CPU reset] --> B[Resident loader reads settings sector A]
    B --> C{Valid update request?}
    C -->|Yes| D[USB loader 3554 F800]
    C -->|No| E[Application entry 0x2020]
    E --> F{USB power and Esc alone?}
    F -->|Yes| G[Request update and restart]
    F -->|No| H[Start keyboard services]
    H -->|Vial update request| G
    G --> A
    D -->|Successful transfer and restart| A
~~~

This diagram shows the regular application. A temporary trial also requests a return early in startup. The manufacturer's application uses its own update command.

### Loader decision

On the sampled board, reset begins in the resident loader. It checks an eight-byte update record at offset 496 in settings sector A. A recognized record selects the USB update path. Otherwise control passes to 0x2020. The sample did not check Esc in this decision. We observed the same branch behavior with several simulated reset sources.

We did not observe a second application integrity check in this reset path. A successful transfer and a successful boot are separate milestones. A damaged application can leave the loader intact and still make it difficult to reach.

### Application handoff

The first 32 payload bytes are an application prefix. The [linker script](../src/flow84.ld) places the ARM vectors directly after it. [start.S](../src/start.S) branches to reset, initializes the stack, clears zero-initialized memory, copies initialized data to RAM and enters the main loop in Thumb mode. The RAM layout reserves the initial 32 bytes for the loader handoff.

[main.c](../src/main.c) starts the watchdog, applies write protection to the code region and initializes the matrix, lighting, power and saved Bluetooth state. With USB power present it samples the matrix 32 times. Only Esc held alone throughout that check asks for an update. The normal path loads the Vial profile and starts USB. A warm USB reconnect while the CPU is running may never pass through this startup check.

## How to recognize the three USB states

| USB identity | Who is running | How an update starts |
|---|---|---|
| 05AC:024F, Flow84@Lofree | Compatible factory application or stock-based VIA version | Vendor HID update request |
| 1209:0002, Flow84 Vial | This project's keyboard application | Flow84 request on the Vial Raw HID interface |
| 3554:F800 | Resident USB loader | Already in update mode. Select this device to upload |

The application disconnects when it restarts. Chrome can ask for access again because the loader is a different USB device. USB identifiers are shared by other products. Verify the physical board separately.

## Returning from Vial

1. [keys.c](../src/keys.c) recognizes the Flow84 update request. The Esc startup path and the QMK bootloader action also call the return routine.
2. [system.c](../src/system.c) stops the watchdog during the settings operation. [storage.c](../src/storage.c) attempts to preserve valid Bluetooth state.
3. The application requests update mode in settings sector A and reads the record back. The normal return routine restarts even if the request could not be verified. Always check which USB device appears.
4. The resident loader makes the decision again. Once the loader is running, the Vial application has no role in the upload.

## Trial versus release

| | Development trial | Public release |
|---|---|---|
| Early startup | Requests loader on the next reset before normal initialization | Boots normally |
| Time limit | Requests a return after 150,000 firmware milliseconds if the loop advances | None |
| After a crash | A reset can reach the loader if the request survived | Usually attempts the application again |
| Intended use | Supervised bench work | Daily use |

The trial image is not a second firmware bank. A return to the loader still requires an installer and a working image. There is no verified independent hardware recovery on this board. See [recovery](RECOVERY.md) before attempting any update.

[History](HISTORY.md) · [Transfer format](UPDATE.md) · [Evidence](TESTING.md)
