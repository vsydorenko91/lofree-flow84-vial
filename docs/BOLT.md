# <img src="bolt-receiver.svg" height="30" alt=""> Logi Bolt

The Flow84 pairs with an unmodified Logi Bolt receiver (046D:C548) as one more keyboard. Other devices keep their places. I tested one receiver on one Mac, next to an MX Master 3S.

## Use

1. Open [Logi Web Connect](https://logiwebconnect.com) in Chrome, or OpenLogi. Only one program should use the receiver, so close the others. Choose the receiver and add a device.
2. Move the switch of the keyboard to BT and hold **Fn + 4** for two seconds. This forgets an earlier receiver and makes the keyboard discoverable.
3. Select **Flow84 Vial**, type the code on the number row of the Flow84 and press Enter.

After that a tap of **Fn + 4** selects the receiver. Both programs paired my keyboard. I haven’t tried Options+ and Solaar.

If you pair the keyboard again, the receiver may keep the earlier record as a disconnected Flow84. You can remove it in the same program.

### With Python

`python tools/bolt.py pair` does the same over the cable, with the switch at ON. `tools/bolt.py` can also list the slots of the receiver, remove the record of a disconnected Flow84, show the radio counters of the keyboard while it types (`watch`) and check the connection. The check presses F18 five times, which a terminal shows as `^[[32~`.

| Works | Does not |
|---|---|
| Keys, six at once plus modifiers | Mouse keys |
| Media keys | More than six keys at once |
| Battery and name by HID++ | Settings in Options+, Flow |

System keys and the Caps Lock light are implemented but not tested through a receiver.

## What the receiver expects

There is no public specification. The messages to the receiver follow [Solaar](https://github.com/pwr-Solaar/Solaar). [EC34](https://github.com/chandler5314/ec34-4in1) had a working keyboard before, and its notes were the starting point. The [MX Keys Mini report sizes](https://github.com/kolezka/logi-bolt-receiver/blob/main/docs/mx-keys-mini-hardware.md) confirmed the formats.

- **Advertising.** Service FD72 with the product number. Later the receiver reads the PnP ID and stores that number. Both are the keyboard’s own, 1209:4684.
- **FD720004 is the kind of device.** With `03 00` the receiver stored a number pad, with `01 00` a keyboard.
- **Fixed reports.** The report map is not read. 1: modifiers and six keys without the reserved byte. 3: two media keys of 16 bits. 4: system keys. 17: HID++, 19 bytes.
- **Service Changed (2A05).** After it was added together with the model and manufacturer strings, the receiver stopped hanging up at the end of a pairing. It subscribes to 2A05 first. When the table in [ble.c](../src/ble.c) changes, `LAYOUT` has to be counted up. The keyboard then sends the indication and the receiver looks at the services again, without a new pairing.
- **New times.** Beside an active mouse the receiver moves the keyboard: a window of 6.25 ms at an interval of 7.5 ms. Listening to its end makes the next event late, and a packet at its start is never heard. [link.c](../src/link.c) listens to one third at a time.
- **Silence.** The receiver allows 66 events without an answer, half a second. In a test of four minutes the connection broke once, for about four seconds: 198 events in a row were missed without a message about a new time. Now the keyboard rests for at most 20 events, and after four missed ones it searches the whole interval. The first version of this search left out the last quarter of the interval, so the connection still broke now and then. With the full search it held for the eleven minutes I watched during normal work with a mouse, and one longer silence ended by itself. `tools/bolt.py watch` shows how often it searched and where it found the receiver.
- **Coming back.** The keyboard alternates directed advertising to the saved address with the ordinary kind. Reconnecting takes about a second.

[hidpp.c](../src/hidpp.c) answers the few HID++ 2.0 questions that lead to the battery: protocol version, feature list, device information, name and unified battery (1004). Feature F840 is our own, for `tools/bolt.py watch`.

## A custom 2.4 GHz receiver

An example of the other way: a receiver with firmware of your own instead of Logitech’s. Fn + 5 chooses it, and [receiver.c](../src/receiver.c) has the keyboard side. I tried it with an 8BitDo Ultimate 2.4G receiver running my own program on an earlier build.

- It uses Bluetooth LE packets in the 2.4 GHz band, at an interval of 7.5 ms. The keyboard opens the connection, and closes it after five seconds without keys.
- Packets are sealed with AES-CCM. The shared key goes to both sides over the cable only.
- The firmware of the receiver is not part of this project. Without such a receiver the key does nothing.
