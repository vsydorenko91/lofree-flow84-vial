// SPDX-License-Identifier: MIT
#include "chip.h"
#include "settings.h"
#include "flow.h"

static void start(void) {
    box_start();
#ifdef FLOW_TRIAL
    while (!loader_arm()) {}            // any reset from here on, a power cut too, starts the loader
#endif
    watchdog_start();
    REG(0x803024u)=0xf0;                // write protection up to 0x20000, only a reset takes it back
    matrix_start();
    lights_start();
    power_start();
    memory_load();
    if (power_cable_now()) {            // Escape opens the loader. On battery it only wakes the keyboard
        bool escape=true;
        for (unsigned n=0; n<32; ++n) {
            uint16_t rows[6];
            scan_rows(rows);
            for (unsigned r=0; r<6; ++r) escape=escape && rows[r]==!r;
        }
        if (escape) loader_enter();
    }
    profile_load();
    usb_start();
}

// Without USB frames there is no millisecond, so make one here. This covers a charger,
// a suspended bus and the time until the keyboard falls asleep.
static void offline(bool busy) {
    static uint16_t quiet;
    static uint8_t unplugged;
    static bool resting;
    if (busy) {
        quiet=unplugged=0;
        if (resting && !usb_suspended()) { resting=false; power_resume(); }
        return;
    }
    if (usb_suspended()) usb_wake();
    if (quiet<1000) { ++quiet; return; }        // frames arrive about every 50 passes
    delay_ms(1);
    tick_ms();
    lights_update(false,false,true);
    if (power_cable()) unplugged=0;
    else if (++unplugged>100) {
        if (power_wants_air()) { air_begin(); return; }
        // ON is for the cable: two red flashes say so now and after every key, then it sleeps again.
        if (power_lever()==LEVER_ON) lights_refuse();
        for (unsigned n=0; n<800 && power_lever()==LEVER_ON; ++n) {
            watchdog_feed();
            delay_ms(1);
            tick_ms();
            lights_update(false,false,true);
            if (power_cable()) return;
        }
        if (!power_wants_air()) power_sleep(power_lever()==LEVER_ON);
        return;
    }
    if (!usb_suspended()) return;
    if (!resting) { resting=true; power_rest(); }
#ifndef FLOW_TRIAL
    if (power_cable() && !any_key()) power_nap();     // without the cable nothing would end it
#endif
}

__attribute__((used,noreturn)) void main_loop(void) {
    start();
    for (;;) {
        watchdog_feed();
        if (!air && power_lever()==LEVER_BT) air_begin();       // also with a computer on the cable
        if (air) air_step();
        else offline(usb_service());
#ifdef FLOW_TRIAL
        if (time_ms()>TRIAL_MS) loader_enter();
#endif
        __asm__ volatile(".global frame_start\nframe_start:\nnop" ::: "memory");
    }
}
