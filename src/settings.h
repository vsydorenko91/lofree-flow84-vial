// What is kept in the last 32 KB of flash: the profile of Vial, and the memory of Bluetooth.
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { HOST_AUTO, HOST_WINDOWS, HOST_MAC, HOSTS };
enum { LAMP_CHARGING, LAMP_CABLE, LAMP_OFF, LAMPS };             // the front lamp
typedef struct {
    uint8_t brightness, breathing, timeout, host, mac;          // mac: the last computer on the cable was one
    uint8_t effect, last_effect, speed, hue, saturation, value; // side strip
    uint8_t lamp:4, strip:4;                                    // strip: lit without the USB too
} Preferences;
Preferences *preferences(void);
void profile_load(void);
void profile_reset(void);               // built-in values, in RAM
void profile_changed(void);
void profile_nkro(void);
void profile_step(void);                // once per millisecond, writes in small pieces
bool profile_saved(void);
bool profile_blank(void);               // nothing was saved since the installation

enum { SLOTS=3, RECEIVER=3, BOLT=4, QUARTERS=40 };               // the fourth slot has no computer of its own
typedef struct {                        // how Bluetooth is doing, or how it ended
    uint8_t why, slot, battery, restarts;                       // unplanned restarts
    uint32_t ms, events;
    uint16_t halted, dozed;                                     // of the time in 1/1000: processor off, everything off
    uint16_t missed, skipped, interval, latency;
    uint8_t reasons[3], start;                                  // of the last disconnections; 0.1 s until the radio worked
} Report;
enum { ON_AIR, FELL_ASLEEP, LEFT, EMPTY, NO_RADIO };                      // why
typedef struct {
    uint32_t format, sequence;
    uint8_t root[16], key[SLOTS][16];   // identity of the keyboard, keys of the computers
    uint8_t base[4], generation[SLOTS], slot, paired, running;
    uint8_t before[2];                  // how the two times on air before the last one ended
    Report report;
    uint8_t receiver[16];               // the key shared with the USB receiver
    uint16_t voltage[QUARTERS];         // every 15 minutes without a cable, 0 where it started
    uint32_t check;                    // unchanged legacy prefix
    struct {
        uint32_t version;
        uint8_t key[16], generation, paired, selected, layout;  // layout: what the receiver knows of the services
        uint8_t peer[8];                // address of the receiver, type first
        uint32_t crc;
    } bolt;
    // How the last meeting with a receiver went, for tools/bolt.py. Never codes, keys or contents.
    struct { uint8_t connections, smp, local_error, peer_error, encrypted, subscribed, pad[2]; } session;
    struct { uint8_t requests, errors, why, bad_op, bad_handle, directed, last[10][2], pad[2]; } after;
} Memory;
extern Memory memory;
static inline unsigned air_slot(void) { return memory.bolt.selected ? BOLT : memory.slot; }
static inline bool air_paired(void) {
    return memory.bolt.selected ? memory.bolt.paired : (memory.paired>>memory.slot)&1;
}
void air_report(Report *now);
void memory_load(void);
void memory_save(void);
bool memory_kept(void);                 // there is such a copy
void memory_keep(void);                 // before an update: a copy where the loader does not erase
