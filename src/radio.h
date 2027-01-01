// SPDX-License-Identifier: MIT
// The Bluetooth LE radio of the OE915, own driver. No Lofree code.
#pragma once
#include <stdbool.h>
#include <stdint.h>
bool radio_start(void);         // call once per millisecond until it returns true
void radio_stop(void);
typedef struct {
    uint16_t header;            // type, address kinds and length as on air
    const uint8_t *data;        // at most 37 bytes
} RadioPacket;
// One advertising event on channel 37, 38 or 39. With a response, listens after
// the packet and answers a scan request for this address. Blocks for up to 6 ms.
// Returns 0, the type of a packet meant for us (its payload is in radio_packet),
// or -1 when the transmitter did not work.
int radio_advertise(unsigned channel, RadioPacket packet, const RadioPacket *response);
extern uint8_t radio_packet[40];

// Data channels, used by link.c. Times are ticks of the 3200 Hz clock, 28 bits.
#define TICKS 0xfffffffu
void radio_rest(void);          // stops the processor for at most 1.25 ms
// Stops the oscillator for about that many ticks, at least 32. Returns how many ticks
// late the processor runs again, negative when a pin ended it or a key is down.
int radio_doze(unsigned ticks);
uint32_t radio_clock(void);
// Tune and listen. phase shifts the slots of 625 us so that the expected packet
// stays away from their edges, where the receiver is deaf.
void radio_open(unsigned channel, uint32_t access, uint32_t crc, unsigned phase);
unsigned radio_phase(void);     // for the next radio_open, valid after a packet
// Waits for a whole packet. 1 received, 0 nothing, -1 damaged. start is when its
// address was recognized.
int radio_hear(uint32_t until, uint32_t *start);
uint32_t radio_heard(void);                         // header of the received packet
void radio_read(uint8_t *data, unsigned size);
bool radio_send(uint32_t header, const uint8_t *data, unsigned size); // 150 us after it
void radio_close(void);

// The other side, used by receiver.c. Waits on an advertising channel for the device with
// this address and sends the request 150 us after it. true: sent, its packet is in radio_packet.
bool radio_find(unsigned channel, const uint8_t address[6], RadioPacket request, unsigned ticks);
// One connection event that begins with our packet, at the next fourth tick of the clock.
// 1: answered, see radio_heard and radio_read, 0: nothing, -1: damaged or not sent.
int radio_call(unsigned channel, uint32_t access, uint32_t crc, uint32_t header, const uint8_t *data, unsigned size, uint32_t *sent);
