// SPDX-License-Identifier: GPL-2.0-or-later
// Work without a computer on the cable: time, slots for three computers, lights, battery, sleep.
#include <string.h>
#include "chip.h"
#include "settings.h"
#include "flow.h"
#include "ble.h"
#include "link.h"
#include "radio.h"

bool air;
static uint32_t begun, quiet, touched, held_since, halted, dozed, seen;
static uint8_t held, part, start_time, lag=40;
static bool slept, enrolling, checking, previous_bolt;
enum { SLEEP_CONNECTED=7200000, SLEEP_ALONE=120000, FORGET_MS=2000, QUARTER=900000 };

static unsigned share(uint32_t ticks) { return ticks/(time_ms()/1000+1)*10/32; }     // of the time in 1/1000
void air_report(Report *r) {
    uint8_t restarts=memory.report.restarts;    // r may be that report
    memset(r,0,sizeof *r);
    r->restarts=restarts;
    r->slot=air_slot()|air_paired()<<4|link_active()<<5|ble_ready()<<6|pairing_entering()<<7;
    r->battery=power_percent();
    r->ms=time_ms();
    r->start=start_time;
    r->events=link_count.events;
    r->halted=share(halted);
    r->dozed=share(dozed);
    r->missed=link_count.missed;
    r->skipped=link_count.skipped;
    r->interval=link_interval();
    r->latency=link_latency();
    memcpy(r->reasons,link_count.reasons,sizeof r->reasons);
}
static void leave(uint8_t why) {        // the loader wipes the RAM, so the report goes to the flash
    if (ble_started()) ble_goodbye(0x15);       // the registers of a radio without power would hang the chip
    memory.before[1]=memory.before[0];
    memory.before[0]=memory.report.why;
    air_report(&memory.report);
    radio_stop();
    memory.report.why=why;
    memory.running=false;
    memory_save();
}
static void sleep(bool keys) {
    leave(FELL_ASLEEP);
    lights_off();
    power_sleep(keys);                  // ends with a restart
}

void air_begin(void) {
    air=true;
    usb_detach();
    power_resume();                     // off while the USB sleeps, and the random numbers need its noise
    usb_reset();
    mac_layout=preferences()->mac;      // what the last computer on the cable was
    keyboard_reset();
    memory.running=true;
    memory_save();
    begun=quiet=time_ms();
}

bool air_enrolling(void) { return enrolling; }

static void forget_bolt(void) {
    ++memory.bolt.generation;           // another address: to the receiver a new keyboard
    memory.bolt.paired=false;
    memset(memory.bolt.key,0,16);
    memset(memory.bolt.peer,0,sizeof memory.bolt.peer);
}
// With the cable, for the tools. check: with the bond as it is, and two keys that mean nothing.
void air_enroll(bool check) {
    checking=check;
    if (memory.bolt.paired && !check) forget_bolt();
    memset(&memory.after,0,sizeof memory.after);
    memset(&memory.session,0,sizeof memory.session);
    previous_bolt=memory.bolt.selected;
    memory.bolt.selected=true;
    enrolling=true;
    air_begin();
}

void air_cancel_key(void) { held=0; }

// --- slots ----------------------------------------------------------------------

static void choose(unsigned slot, bool forget) {
    if (slot==RECEIVER) { if (!receiver_known()) return; forget=false; }     // its key comes over USB
    if (slot>BOLT || (slot==air_slot() && !forget)) return;
    if (link_active()) {
        ble_goodbye(0x13);
        if (link_active()) return;
    }
    memory.bolt.selected=slot==BOLT;
    if (slot!=BOLT) memory.slot=slot;
    if (forget && slot==BOLT) forget_bolt();
    else if (forget) {
        ++memory.generation[slot];      // another address: to the computers a new keyboard
        memory.paired&=~(1u<<slot);
        memset(memory.key[slot],0,16);
    }
    memory_save();
    ble_new_slot();
}
// A tap selects the computer, two seconds make room for a new one.
void air_key(unsigned slot, bool pressed) {
    if (!air || enrolling) return;
    if (pressed) { held=slot+1; held_since=time_ms(); }
    else if (held==slot+1) { held=0; choose(slot,false); }
}

// All lights blink: slowly while the slot is free for a new computer, fast while it
// looks for the known one, and in short flashes after half a minute, with sleep in
// between. They stay on while it waits for the code.
static void indicator(void) {
    uint32_t now=time_ms();
    bool on=pairing_entering() || (ble_patient() ? (now&2047)<100 : !(now>>(air_paired() ? 7 : 9)&1));
    lights_signal=ble_ready() || (receiver_chosen() && !receiver_missing()) ? 0 : on ? 2 : 1;
}

// --- time -------------------------------------------------------------------------

static unsigned milliseconds(void) {    // since the last call
    static bool known;
    if (!ble_started()) {
        if (start_time<255) start_time=(time_ms()-begun)/100;
        if (start_time>=100) { leave(NO_RADIO); restart(); }    // ten seconds: blinking in vain helps nobody
        delay_ms(1);
        return 1;
    }
    uint32_t now=radio_clock(), passed=(now-seen)&TICKS;
    if (passed) box_time(now);
    seen=now;
    if (!known || passed>TICKS/2) { known=true; return 0; }     // never backwards
    unsigned units=passed*5+part;       // 3.2 ticks each
    part=units%16;
    return units/16;
}
static void ticks(unsigned ms, bool pressed) {
    if (slept && ms>1) {                // nothing went on meanwhile
        tick_skip(ms-1);
        lights_skip(ms-1);
        ms=1;
    }
    slept=false;
    while (ms--) {
        tick_ms();
        lights_update(true,pressed,true);
        profile_step();
    }
}

static void battery(void) {
    static uint32_t next;
    static bool begun;
    if (power_cable() || (int32_t)(time_ms()-next)<0 || !power_raw()) return;
    for (unsigned add=begun || !memory.voltage[QUARTERS-1] ? 1 : 2; add; --add) {
        memmove(memory.voltage,memory.voltage+1,sizeof memory.voltage-2);
        memory.voltage[QUARTERS-1]=add==2 ? 0 : power_raw();
    }
    begun=true;
    next=time_ms()+QUARTER;
    memory_save();
}

// Everything off until the next event that must be heard, or a key. The oscillator
// needs about 9 ms to start again, lag follows what was measured.
static bool doze(void) {
    enum { LEAST=32, MOST=2560 };       // the watchdog waits for 1.5 s
    if (!lights_dark() || power_measuring() || !profile_saved() || pairing_entering() || time_ms()-touched<1000) return false;
    unsigned pause=ble_quiet();
    if (pause<lag+LEAST) return false;
    pause-=lag;
    uint32_t from=radio_clock();
    int late=radio_doze(pause<MOST ? pause : MOST);
    if (late>=lag) lag=late<200 ? late+2 : 200;
    else if (late>=0 && late+4<lag) --lag;
    dozed+=(radio_clock()-from)&TICKS;
    slept=true;
    return true;
}

void air_step(void) {
    unsigned ms=milliseconds();
    if (ms) at(AT_LOOP);
    ble_step();
    if (!ms) {                          // nothing to do before the next event but to look at the keys
        if (ble_pause()<6) return;
        if (doze()) return;
        uint32_t from=radio_clock();
        radio_rest();
        halted+=(radio_clock()-from)&TICKS;
        return;
    }
    uint16_t rows[6];
    bool pressed=false;
    at(AT_KEYS);
    scan_rows(rows);
    for (unsigned r=0; r<6; ++r) pressed|=rows[r]!=0;
    if (pressed) touched=time_ms();
    ticks(ms,pressed);
    at(AT_TICKS);
    ble_scan(rows);
    indicator();
    if (held && time_ms()-held_since>=FORGET_MS) { unsigned slot=held-1; held=0; choose(slot,true); }
    if (pressed || pairing_entering() || power_cable()) quiet=time_ms();
    battery();
#ifndef FLOW_TRIAL                      // a trial is told by the tools to begin, whatever the lever says
    static uint32_t idle;               // since when it does not work; five good seconds are enough
    if (!ble_ready()) idle=time_ms();
    if (enrolling && power_cable() && time_ms()-begun<60000 && time_ms()-idle<(checking ? 8000 : 5000)) {
        uint32_t good=time_ms()-idle;
        static bool down;
        bool now=checking && good>=2000 && good<7000 && good/500&1;
        if (now!=down) { down=now; host_consumer_send(now ? 0x2ff : 0); keyboard_check(now); }
        if (!memory.session.connections || link_active() || time_ms()-begun<8000) return;
    }
    if (enrolling || !power_wants_air()) {
        if (!power_cable()) sleep(power_lever()==LEVER_ON);
        leave(LEFT);
        if (enrolling && !memory.bolt.paired && !previous_bolt) {
            memory.bolt.selected=false;
            memory_save();
        }
        restart();                      // decides anew between USB and sleep
    }
#endif
    if (!power_cable() && !power_percent()) sleep(false);       // empty: keys do not wake it any more
    if (time_ms()-quiet>(ble_ready() || receiver_chosen() ? SLEEP_CONNECTED : SLEEP_ALONE)) sleep(true);
}

bool air_pump(void) {                   // called from inside a scan
    watchdog_feed();
    ticks(milliseconds(),true);
    ble_step();
    return ble_ready();
}
