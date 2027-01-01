// SPDX-License-Identifier: MIT
// Link Layer of a single Bluetooth LE connection, peripheral side.
#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef struct {
    uint32_t events, missed, skipped;           // skipped: the firmware was late
    uint32_t rested;                            // left out because nobody had anything to say
    uint8_t reasons[4];                         // HCI codes of the last disconnections
    // for tools/bolt.py watch
    uint16_t bad;                               // packets with a wrong checksum
    uint16_t updates, late, maps;               // new times, those that came too late, new channels
    uint16_t searches, found;                   // the other side was silent and looked for, and heard again
    uint8_t silent;                             // the longest silence, in events
    int8_t moved;                               // where it was found, in ticks from the expected time
    uint16_t wait;                              // longest time a packet waited for its acknowledgement, in ticks
} LinkCounters;
extern LinkCounters link_count;
bool link_active(void);
void link_start(const uint8_t *request);        // payload of CONNECT_IND, just received
unsigned link_interval(void), link_latency(void);
void link_step(void);                           // call often, blocks for the length of an event when due
unsigned link_pause(void);                      // ticks until it needs the processor
unsigned link_quiet(void);                      // the same, with the events that may be left out
bool link_work(void);                           // something to do between two events
void link_terminate(uint8_t reason);            // tell the computer, then close with 0x16
void link_key(const uint8_t *ltk);              // 16 bytes, or 0: there is none
// One L2CAP fragment at a time. first: start of an L2CAP packet.
bool link_can_send(void);
bool link_send(bool first, const uint8_t *data, unsigned size);
// Supplied by ble.c
extern bool link_ready(void);                   // link_received may be called
extern void link_received(bool first, const uint8_t *data, unsigned size);
extern void link_key_wanted(const uint8_t *random_ediv);        // 10 bytes, answer with link_key
extern void link_encrypted(void);
