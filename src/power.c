// SPDX-License-Identifier: MIT
// Battery, cable, the lever and sleep. Register order as in the stock v2.52, addresses in the comments.
#include "chip.h"
#include "flow.h"

#define HALT SYS(4)
#define ADC REG(0x806700u)
#define ADC_DATA REG(0x806704u)
enum { CABLE=1<<15, CHARGED=1<<12, LEVER=1<<14, COLUMNS=0x00fe00ff };

static bool sampling, plugged, full, adc;
static uint8_t samples, gap, waited, percent, steady, plug_time, full_time, lever, lever_next, lever_time;
static uint16_t mean;
static uint32_t sum, next;

#ifdef FLOW_TRIAL
bool power_cable(void) { return plugged && !air; }  // on air a trial behaves as on battery
#else
bool power_cable(void) { return plugged; }
#endif
bool power_cable_now(void) { return GPIO(0x0c)&CABLE; }
bool power_full(void) { return full; }
uint8_t power_percent(void) { return percent; }
uint16_t power_raw(void) { return mean; }
uint8_t power_lever(void) { return lever; }
bool power_wants_air(void) { return lever==LEVER_BT || (lever==LEVER_ON && !plugged); }
bool power_measuring(void) { return adc; }

// --- battery ------------------------------------------------------------------

static void adc_on(void) {              // 0x1865c
    at(AT_ADC_ON);
    GPIO(0x18)|=0x2000;
    GPIO(0x1c)|=0x200000;
    GPIO(0x18)&=0xdfdfffdfu;
    SYS(8)&=~1u;
    SYS(8)=0x0a;
    ADC=0x2a9;
    ADC=0x1206a9;
    ADC=0x1206a9;
    ADC|=0x100;
    IRQ_ENABLE&=~ADC_IRQ;
    adc=true;
    gap=0;
}
static void adc_off(void) {             // 0x170ec
    at(AT_ADC_OFF);
    ADC&=~7u;
    SYS(8)|=1;
    IRQ_ENABLE&=~ADC_IRQ;
    GPIO(0x18)|=0x20;
    GPIO(0x18)&=0xdfdfdfffu;
    GPIO(0x1c)&=~0x200000u;
    GPIO(0x1c)&=~0x20u;
    sampling=adc=false;
}
static void convert(void) {
    ADC|=5;
    IRQ_PENDING=ADC_IRQ;
}
static bool converted(void) { return !(ADC&(1u<<29)) && (IRQ_PENDING&ADC_IRQ); }
static unsigned result(void) {
    unsigned value=ADC_DATA&0xffff;
    ADC|=0x100;
    IRQ_PENDING=ADC_IRQ;
    ADC&=~7u;
    return value;
}

// Table of the stock at 0x15da8: the first value of each 5% step, in mV.
static unsigned level(unsigned raw) {
    static const uint16_t first[20]={3106,3371,3434,3491,3549,3607,3660,3695,3735,3770,
        3810,3837,3863,3890,3917,3948,3974,4001,4027,4058};
    unsigned n=0;
    while (n<20 && raw*454u>=first[n]*100u) ++n;
    return n*5;
}

// One conversion every 40 ms, 32 for a mean, as in 0x16b74 and 0x16a98. On battery
// they follow each other at once, and then the ADC is off for a minute.
static void battery_tick(void) {
    if (!adc) {
        if (air && (power_cable() || (int32_t)(time_ms()-next)>=0)) adc_on();
        return;
    }
    if (!sampling) {
        if (++gap<(power_cable() ? 40 : 3)) return;
        gap=waited=0;
        sampling=true;
        convert();
        return;
    }
    if (!converted()) {
        if (++waited<20) return;        // give up on this one
        ADC&=~7u;
        sampling=false;
        return;
    }
    sampling=false;
    sum+=result();
    if (++samples<32) return;
    mean=sum>>5;
    samples=sum=0;
    if (air && !power_cable()) { adc_off(); next=time_ms()+60000; }
    // One step after eight equal answers, and never against the direction the charger allows.
    unsigned now=level(mean);
    if (percent>100) percent=now;
    if (now==percent) steady=0;
    else if (++steady==8) {
        steady=0;
        if (now>percent) percent+=5;
        else if (!power_cable() || full) percent-=5;
    }
}

int power_noise(void) {
    if ((SYS(8)&3)!=2) return -1;       // switched off
    ADC|=0x100;
    ADC&=~7u;
    sampling=false;
    convert();
    for (unsigned i=0; !converted(); ++i) if (i>2000) return -1;
    return result();
}

// --- inputs ----------------------------------------------------------------------

static uint8_t lever_now(void) {        // 0x16dd8: two contacts
    bool bt=GPIO(0x0c)&LEVER, on=GPIO(0x24)&LEVER;
    return bt==on ? LEVER_OFF : bt ? LEVER_BT : LEVER_ON;
}
static void debounce(bool now, bool *state, uint8_t *time) {        // 0x16c64
    if (now==*state) *time=0;
    else if (++*time>50) { *state=now; *time=0; }
}
bool power_settled(void) { return lever_now()==lever && power_cable_now()==plugged; }
void power_tick(void) {
    uint8_t position=lever_now();
    if (position!=lever_next) { lever_next=position; lever_time=0; }
    else if (lever!=position && ++lever_time>40) lever=position;
    debounce(GPIO(0x0c)&CABLE,&plugged,&plug_time);
    debounce(GPIO(0x1c)&CHARGED,&full,&full_time);
    battery_tick();
}

void power_start(void) {
    GPIO(0x08)|=0x4040;                 // 0x1a422: the lever, pull-ups
    GPIO(0x0c)|=0x400000;
    GPIO(0x08)&=0xbfbfffffu;
    GPIO(0x20)|=0x4040;
    GPIO(0x24)|=0x400000;
    GPIO(0x20)&=0xbfbfffffu;
    GPIO(0x08)|=0x8080;                 // 0x1a44e: the cable, and the charger with a pull-up
    GPIO(0x0c)|=0x800000;
    GPIO(0x08)&=0x7f7fffffu;
    GPIO(0x18)|=0x1010;
    GPIO(0x1c)|=0x100000;
    GPIO(0x18)|=0x100000;
    percent=255;
    plugged=true;                       // corrected within 50 ms, sleep needs a confirmed answer
    adc_on();
    delay_ms(2);
    lever=lever_next=lever_now();
}

// --- sleep ---------------------------------------------------------------------------

void power_rest(void) { lights_off(); adc_off(); }
void power_resume(void) { adc_on(); }

// Pin interrupts, 0x19484 and 0x186e8: any change of the cable and the lever, and a new key.
static void wake_on(bool keys) {
    enum { SECOND=1<<6 };               // the other contact of the lever, in the next block
    GPIO(0x40)=~(uint32_t)(CABLE|LEVER)|(GPIO(0x0c)&(CABLE|LEVER));     // 1 wakes when it falls, 0 when it rises
    GPIO(0x44)=GPIO(0x24)&LEVER ? 0xff : 0xff&~SECOND;
    GPIO(0x50)=~0u;
    GPIO(0x54)=0xff;
    GPIO(0x48)=(keys ? COLUMNS : 0)|CABLE|LEVER;
    GPIO(0x4c)=SECOND;
    IRQ_PENDING=GPIO_IRQ;
    IRQ_ENABLE|=GPIO_IRQ;
}
static void wake_done(void) {           // 0x1719c and 0x1715c
    GPIO(0x48)=0;
    GPIO(0x4c)=0;
    GPIO(0x50)=~0u;
    GPIO(0x54)=0x7f;
    IRQ_ENABLE&=~GPIO_IRQ;
    IRQ_PENDING=GPIO_IRQ;
}
__attribute__((noinline)) static void halt(void) { // 0x169f8
    HALT=1;
    __asm__ volatile(".global cpu_halt\ncpu_halt:\nnop\nnop\nnop\nnop" ::: "memory");
}
static bool column_low(void) { return ((~GPIO(4)>>8)&0xff) || ((~GPIO(0x14)>>8)&0xfe); }

void power_nap(void) {
    at(AT_NAP);
    watchdog_stop();                    // 0x20e00: a suspended computer can take hours
    GPIO(0x24)&=~63u;                   // all rows low: any key pulls a column down
    wake_on(true);
    for (unsigned i=0; i<60; ++i) __asm__ volatile("nop");
    if (!column_low() && power_settled()) halt();
    wake_done();
    GPIO(0x24)|=63;
    watchdog_start();
}

// 0x169c4 and 0x16a00: the oscillator stops until a pin or the baseband wants something.
static void deep_halt(void) {
    IRQ_GATE=0;
    SYS(0x4c)=0x1000ff;
    SYS(0x6c)=4;
    IRQ_GATE=3;
    SYS(0)=0x130;
    SYS(0x5c)=0x8f;
    halt();
    if (SYS(0)&1) return;
    SYS(0x5c)=0x82;
    SYS(0)=0x1b1;
    SYS(0x4c)&=~0xff0000u;
    SYS(0x4c)|=0x150000u;
    SYS(0x6c)=0xff;
}

// The same between two radio events. Any key, the cable and the lever end it early.
bool power_doze(void) {
    uint32_t others=IRQ_ENABLE;
    GPIO(0x24)&=~63u;                   // all rows low: any key pulls a column down
    IRQ_PENDING=RADIO_IRQ;
    IRQ_ENABLE=RADIO_IRQ;
    wake_on(true);
    for (unsigned i=0; i<60; ++i) __asm__ volatile("nop");
    bool quiet=!column_low() && power_settled();
    if (quiet) { at(AT_HALT); deep_halt(); at(AT_AWAKE); }
    wake_done();
    GPIO(0x24)|=63;
    IRQ_ENABLE=others;
    IRQ_PENDING=RADIO_IRQ;
    return quiet;
}

void power_sleep(bool keys) {
    at(AT_PLANNED);
    usb_detach();
    power_rest();
    watchdog_stop();
    if (keys) GPIO(0x24)&=~63u;
    uint8_t position=lever_now();
    for (;;) {
        IRQ_ENABLE=0;
        wake_on(keys);
        delay_ms(1);
        if ((keys && column_low()) || power_cable_now()) restart();
        if (lever_now()!=position) {
            delay_ms(40);
            if (lever_now()!=position) restart();
        }
        deep_halt();
        wake_done();
    }
}
