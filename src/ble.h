// The Bluetooth LE keyboard. radio.c is the transmitter, link.c the connection, ble.c the
// services and reports, pairing.c the code, air.c when all this happens.
#pragma once
#include <stdbool.h>
#include <stdint.h>
enum { CID_ATTRIBUTES=4, CID_SIGNALS, CID_PAIRING };

// ble.c
void ble_step(void);                    // call often
void ble_scan(const uint16_t rows[6]);  // once for every scan of the switches
bool ble_started(void);                 // the radio keeps the time from here on
bool ble_ready(void);                   // encrypted, the computer listens
unsigned ble_pause(void);               // ticks until there may be work
unsigned ble_quiet(void);               // until there must be
bool ble_patient(void);                 // no computer for a while, advertising slowly
void ble_new_slot(void);                // says goodbye, then it is another keyboard
void ble_goodbye(uint8_t why);
uint8_t *ble_out(void);                 // 65 bytes for the next packet
void ble_send(unsigned channel, unsigned size);
bool ble_sending(void);
void ble_addresses(uint8_t them[7], uint8_t us[7]);     // of the connection, type and high byte first

// receiver.c: instead of a computer the own USB receiver
typedef struct { uint32_t connections, events, missed, skipped, lost, first; } ReceiverCounters;   // first: ticks to the first packet, +1
extern ReceiverCounters receiver_count;
bool receiver_known(void), receiver_chosen(void), receiver_ready(void);
bool receiver_missing(void);            // wanted for a second and not there
uint8_t receiver_lights(void);
void receiver_reset(void);
void receiver_step(void);
void receiver_scan(const uint16_t rows[6]);
unsigned receiver_pause(void), receiver_quiet(void);

#define NAME "Flow84 Vial"
enum { VERSION=4 };                     // of the firmware, the number of the beta

// hidpp.c: questions of the computer behind a Bolt receiver, mostly about the battery
enum { HIDPP_SIZE=19 };
extern const uint8_t bolt_product[7];   // PnP ID
void hidpp_reset(void);
void hidpp_question(const uint8_t *question);
const uint8_t *hidpp_next(void);        // an answer or news, or 0

// pairing.c
void pairing_reset(void);
void pairing_received(const uint8_t *data, unsigned size);
void pairing_scan(const uint16_t rows[6]);
bool pairing_step(bool bonded);         // after the key is kept the rest follows. false: it takes too long
bool pairing_entering(void);            // waits for the code
const uint8_t *pairing_key(void);       // just agreed, or 0
