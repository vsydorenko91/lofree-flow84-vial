# Bluetooth LE on the Flow84

[Русская версия](RADIO-RU.md) · [Project history](HISTORY.md) · [Test coverage](TESTING.md)

I developed the Flow84 port without access to a compatible BK3635 SDK. I used the behavior of the original OE915 v2.52 firmware and the public headers for the related BK3633 as clues. Some peripheral addresses differ between the chips. The register descriptions below are observations from the development board, not a vendor specification.

## What runs on the keyboard

The Bluetooth LE stack was written for this keyboard. It handles the peripheral side of a keyboard connection. It does not aim to implement every Bluetooth profile.

| Source | Responsibility |
|---|---|
| [keys.c](../src/keys.c) | QMK actions, active layers and reports for both transports |
| [air.c](../src/air.c) | Wireless mode, device slots, connection indicators and sleep policy |
| [ble.c](../src/ble.c) | Advertising, L2CAP, ATT/GATT, battery service and HID over GATT |
| [pairing.c](../src/pairing.c) | LE Secure Connections, passkey entry and pairing state |
| [link.c](../src/link.c) | Connection events, acknowledgements, control messages and timing |
| [radio.c](../src/radio.c) | BK3635 radio initialization, calibration, packet buffers and timers |
| [power.c](../src/power.c) | Power management, battery sampling and wake sources |
| [storage.c](../src/storage.c) | Onboard profiles and saved Bluetooth state |
| [hidpp.c](../src/hidpp.c) | Battery and name for a [Logi Bolt receiver](BOLT.md) |
| [receiver.c](../src/receiver.c) | Experimental link to an own USB receiver |
| [crypto.c](../src/crypto.c) | Link encryption, message authentication and random number generation |

The implementation uses [micro-ecc and tiny-AES-c](../licenses/README.md) for cryptographic primitives. Bumble is the independent peer used by the tests. It runs on the development computer. The shipping firmware has no dependency on Bumble, BTstack or the original Lofree application.

## Radio register notes

| Address | Observed use |
|---|---|
| `0x800018 = 0`, `0x800030 = 2` | Radio block power configuration |
| `0x800038` bit 0 | Reset during initialization |
| `0x801400 + 4n` | Transceiver registers, indexed like the BK3633 addXVR_Reg definitions |
| `0x801490` | Bits 0–6 select the frequency offset above 2400 MHz, bits 7–10 control power and bits 11–15 use 0x14 |
| `0x801448`, `0x8014C0` bits 8–16 | Modulator calibration measurement and result. The development board produced 0x10010011 |
| `0x826010` | Receive phase within a 625 µs slot. Only the low half is used |
| `0x82601C` | 3,200 Hz radio clock |
| `0x826020` bit 5 | Switch timekeeping to the slow oscillator. Event 15 indicates readiness |
| `0x8260A0` bits 0–13 | Wake timer in 2.5 ms units, event 5 |
| `0x826028` | Low half masks events. A set bit in the high half clears the corresponding pending event |
| `0x82602C` | Events 0–3 mark slot phases, 4 receive, 6 transmit, 13 no packet, 14 access address detected |
| `0x826200`, `0x826400` | Transmit and receive buffers |
| `0x82A000` | Enable, clock, transmit, encryption, activity and reset controls. Bits 16–21 select the channel |
| `0x82A014`, `0x82A01C` | Access address and initial CRC value |
| `0x82A018` bit 8 | CRC error |
| `0x82A020`, `0x82A030`, `0x82A038` | AES-CCM key, IV and packet counter registers |
| `0x82A040`, `0x82A044` | Transmit and receive packet headers |

The radio handles whitening, CRC and the 150 µs interframe interval. The receiver opens automatically after transmission. Transceiver tuning values came from observations of the original firmware. Calibration results and timing margins can vary across boards.

## What made the connection reliable

**Clock drift.** The computer and keyboard clocks drift apart. Without correction a packet eventually falls outside its slot. After reception the driver measures the phase and adjusts the next event toward 256 µs into the slot. Including the upper bits of the phase register made the connection drop after about half a second.

**Pairing latency.** A public-key operation took about 1.4 seconds on this board. During testing the Mac and iPhone could give up after about 720 ms of silence. The [builder](../build.py) inserts an ecc_yield call in the generated micro-ecc source so the keyboard continues servicing the link during pairing. Reconnecting with a saved bond avoids repeating the full pairing exchange.

**Deadlines.** An eight-packet queue lets incoming packets wait while urgent link control commands are handled. Some commands take effect at a specific future connection event. Even two additional divisions in the receive-to-transmit path could miss the 150 µs turnaround on this CPU.

**Subscriptions.** The Mac and iPhone tried to subscribe to keyboard notifications before pairing. Requiring authentication for those reports prompted the host to request pairing. Allowing an early subscription could leave a connected keyboard that produced no input.

## Staying connected while asleep

The CPU was waking immediately until the driver masked unrelated radio events. For deeper sleep, radio_doze and power_doze move timekeeping to the slow oscillator, set the wake timer and leave only event 5 enabled. The main oscillator can then stop while radio configuration and timekeeping survive. The CPU resumed roughly 9 ms after the alarm in the development tests. The firmware adjusts the wake margin as it runs.

**The hang in Beta 1 and 2.** Between events the CPU stops for up to 1.25 ms, about 675 times a second while the lights are on. If the wake event arrived almost at the moment of the halt, the CPU never woke. The watchdog restarted the keyboard after about 1.5 seconds, and the computer reconnected a few seconds later. In use I saw two such restarts within 20 minutes. Aiming halts at that moment on the real board reproduced the hang within seconds. The event comes with every fourth tick of the 3200 Hz clock, so [radio.c](../src/radio.c) no longer halts during the last tick before it. The same test then completed 20,000 halts. The model in [chip.py](../tests/chip.py) now rejects a halt that close to the event.

In one series of short trials, phase drift over 0.46 seconds was about 100 µs with sleep and 20 µs without it. Compensating for the measured drift reduced residual error to roughly ±10 µs. Missed first packets after sleep dropped from about 8% to 2–4% in those trials. These figures describe specific observations. Battery runtime and behavior across different hosts still need longer tests.

## Pairing and security

The keyboard uses LE Secure Connections with a passkey displayed by the computer. Key reports require encryption. A peer without a usable key times out after a minute. A failed integrity check closes the link. Pairing keys stay out of Vial profile exports.

The firmware samples noise from the battery ADC. Its internal readiness threshold counts 640 changed samples. The ADC must resume after USB suspend, otherwise the keyboard can flash its connection indicator without becoming ready to advertise. The sampling budget is an engineering assumption, not a certified entropy measurement.

The tests compare behavior with specification examples, Python cryptography and the Bumble Bluetooth stack. There has been no independent security audit.
