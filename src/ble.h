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

// pairing.c
void pairing_reset(void);
void pairing_received(const uint8_t *data, unsigned size);
void pairing_scan(const uint16_t rows[6]);
bool pairing_step(bool bonded);         // after the key is kept the rest follows. false: it takes too long
bool pairing_entering(void);            // waits for the code
const uint8_t *pairing_key(void);       // just agreed, or 0
