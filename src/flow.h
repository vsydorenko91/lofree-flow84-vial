// The parts of the firmware for each other. chip.h has the hardware, settings.h what is kept.
#pragma once
#include <stdbool.h>
#include <stdint.h>

// keys.c: QMK and Vial
#define KEY_BYTES 29                    // modifiers and a bit for every key
void keyboard_reset(void);
void keyboard_scan(const uint16_t rows[6]);     // once per millisecond
bool keyboard_next(uint8_t report[KEY_BYTES]);  // a change to send
void keyboard_state(uint8_t report[KEY_BYTES]);
void keyboard_again(void);              // the format changed: send the state once more
enum { NOTHING, MEDIA, SYSTEM, MOUSE }; // also the report numbers
unsigned extra_next(uint8_t data[5], unsigned *size);   // which report has a change
void extra_state(uint8_t media[2], uint8_t *system);
bool switches_held(void);
void select_layers(void);               // of Windows or of the Mac
void vendor_request(uint8_t data[32]);  // Vial and the tools
void tick_ms(void);
void tick_skip(unsigned ms);            // slept through
uint32_t time_ms(void);

// usb.c
extern bool boot_protocol;              // eight-byte key reports
extern uint8_t configured, mac_layout, idle_rate, media_idle, leds;
extern const uint8_t report_map[];      // for Bluetooth: keys, then the extra reports
unsigned report_map_size(void);
void usb_start(void);
void usb_reset(void);
bool usb_suspended(void);
bool usb_service(void);                 // false: nothing happened
bool usb_pump(void);                    // for QMK code that waits, false without a computer
void usb_wake(void);                    // the suspended computer, when a key was pressed

// air.c: without a computer on the cable
extern bool air;                        // USB is out of use until the next restart
void air_begin(void);
void air_enroll(bool check);
void host_consumer_send(uint16_t usage);
void keyboard_check(bool down);         // F18, which no computer uses
bool air_enrolling(void);
void air_cancel_key(void);
void air_step(void);
bool air_pump(void);
void air_key(unsigned slot, bool pressed);
