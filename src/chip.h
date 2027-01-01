// The OE915 (BK3635) as far as this keyboard uses it. Addresses were read out of the stock v2.52.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
// Variables of the files that include this survive keyboard_reset(), which clears those of QMK.
#pragma clang section bss=".bss.device" data=".data.device"

#define REG(address) (*(volatile uint32_t *)(uintptr_t)(address))
#define SYS(offset) REG(0x800000u+(offset))
#define GPIO(offset) REG(0x806500u+(offset))
#define PWM(offset) REG(0x806100u+(offset))
#define USB(offset) (*(volatile uint8_t *)(uintptr_t)(0x804000u+(offset)))

#define CLOCKS SYS(0x24)
#define IRQ_ENABLE SYS(0x40)            // interrupts stay masked, they only end a halt
#define IRQ_GATE SYS(0x44)
#define IRQ_PENDING SYS(0x48)
enum { ADC_IRQ=1<<8, GPIO_IRQ=1<<9, USB_IRQ=1<<11, RADIO_IRQ=1<<23 };

// system.c
void delay_ms(unsigned ms);
void watchdog_start(void);
void watchdog_feed(void);
void watchdog_stop(void);
void usb_detach(void);
void restart(void);                     // the update marker decides what starts
bool loader_arm(void);                  // write the marker
void loader_enter(void);
enum { STORE=0x20000, STORE_END=0x28000, SECTOR=512 };
bool store_erase(uint32_t address);     // one sector
bool store_program(uint32_t address, uint32_t word);
void settings_read(void *data, unsigned size);          // a separate sector that updates do not erase
bool settings_write(const void *data, unsigned size);   // nothing: only erase

// The black box: where the firmware was when the watchdog had to restart it.
enum { AT_LOOP=1, AT_EVENT, AT_ADVERT, AT_REST, AT_RESTED, AT_DOZE, AT_SLOW, AT_HALT, AT_AWAKE, AT_FAST, AT_DOZED,
       AT_KEYS, AT_TICKS, AT_FLASH, AT_ADC_ON, AT_ADC_OFF, AT_NAP, AT_LINK, AT_PLANNED };
void at(uint8_t place);
void box_time(uint32_t clock);
void box_start(void);                   // keeps what an unplanned end left behind
const uint8_t *box_last(void);          // 28 bytes: how many, time, clock, the last 16 places

// matrix.c
void matrix_start(void);
void scan_rows(uint16_t rows[6]);
bool any_key(void);

// power.c
enum { LEVER_OFF, LEVER_ON, LEVER_BT };
void power_start(void);
void power_tick(void);                  // once per millisecond
bool power_cable(void);
bool power_cable_now(void);             // not debounced
bool power_settled(void);               // cable and lever are as they were a moment ago
bool power_full(void);
uint8_t power_percent(void);            // 255 until the first measurement
uint16_t power_raw(void);
uint8_t power_lever(void);
bool power_wants_air(void);             // BT. ON is the cable alone
int power_noise(void);                  // one conversion for the random numbers, negative without the ADC
void power_rest(void);                  // lights and ADC off
void power_resume(void);
bool power_doze(void);                  // deep halt until the radio or a pin, false: something is pressed
bool power_measuring(void);             // the ADC is on
void power_nap(void);                   // on a suspended bus, until anything happens
void power_sleep(bool keys);            // until the cable, the lever or a key, then restart

// lights.c
void lights_start(void);
void lights_off(void);
bool lights_dark(void);
void lights_battery(void);              // show the charge on the strip for two seconds
void lights_refuse(void);               // two red flashes
void lights_skip(unsigned ms);          // slept through
void lights_update(bool active, bool pressed, bool tick);
extern uint8_t lights_signal;           // of Bluetooth: 1 all dark, 2 white keys and a blue strip
